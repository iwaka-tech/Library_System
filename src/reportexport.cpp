#include "reportexport.h"

#include <QSaveFile>
#include <QSettings>

namespace ReportExport {

QChar systemCsvSeparator()
{
    // "List separator" от регионалните настройки на Windows. Qt (QLocale)
    // не го дава, затова го четем от регистъра, където Windows го пази.
    const QSettings region(QStringLiteral("HKEY_CURRENT_USER\\Control Panel\\International"), QSettings::NativeFormat);
    return region.value(QStringLiteral("sList")).toString() == QLatin1String(",") ? QChar(u',') : CsvSeparator;
}

QString csvField(const QString &value, QChar separator)
{
    QString field = value;

    // CSV injection: Excel тълкува клетка, започваща с тези знаци, като
    // формула (напр. "=HYPERLINK(...)" в заглавие на книга). Апострофът
    // отпред я превръща в обикновен текст.
    static const QString formulaStarts = QStringLiteral("=+-@\t\r");
    if (!field.isEmpty() && formulaStarts.contains(field.front()))
        field.prepend(QLatin1Char('\''));

    const bool needsQuotes = field.contains(separator) || field.contains(QLatin1Char('"'))
                             || field.contains(QLatin1Char('\n')) || field.contains(QLatin1Char('\r'));
    if (!needsQuotes)
        return field;

    field.replace(QLatin1String("\""), QLatin1String("\"\""));
    return QLatin1Char('"') + field + QLatin1Char('"');
}

namespace {

QString csvLine(const QStringList &cells, QChar separator)
{
    QStringList fields;
    fields.reserve(cells.size());
    for (const QString &cell : cells)
        fields << csvField(cell, separator);
    return fields.join(separator) + QStringLiteral("\r\n");
}

QString formatDate(const QDate &date)
{
    return date.toString(QStringLiteral("dd.MM.yyyy"));
}

} // namespace

QString toCsv(const Report &report, QChar separator)
{
    // Само таблицата - без заглавие и дата отгоре, за да може файлът
    // да се сортира и филтрира в Excel без допълнителна обработка.
    QString csv = csvLine(report.headers, separator);
    for (const QStringList &row : report.rows)
        csv += csvLine(row, separator);
    return csv;
}

bool saveCsv(const Report &report, const QString &filePath, QString *errorMessage)
{
    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly)) {
        if (errorMessage)
            *errorMessage = QStringLiteral("Файлът не може да бъде създаден:\n%1").arg(file.errorString());
        return false;
    }

    static const QByteArray utf8Bom("\xEF\xBB\xBF");
    file.write(utf8Bom);
    file.write(toCsv(report, systemCsvSeparator()).toUtf8());

    // commit() заменя целевия файл чак сега, след като всичко е записано.
    if (!file.commit()) {
        if (errorMessage)
            *errorMessage = QStringLiteral("Файлът не е записан:\n%1").arg(file.errorString());
        return false;
    }
    return true;
}

QString toHtml(const Report &report)
{
    // QTextDocument разбира подмножество на HTML 4 и CSS - затова
    // таблицата е с атрибути (border, cellpadding), а не с модерен CSS.
    QString html = QStringLiteral(
        "<html><head><meta charset=\"utf-8\"><style>"
        "body { font-family: 'Segoe UI', Arial, sans-serif; font-size: 9pt; }"
        "h1 { font-size: 15pt; margin-bottom: 2px; }"
        "th { background-color: #E0E0E0; font-weight: bold; }"
        "</style></head><body>");

    html += QStringLiteral("<h1>%1</h1>").arg(report.title.toHtmlEscaped());
    html += QStringLiteral("<p>");
    if (!report.criteria.isEmpty())
        html += report.criteria.toHtmlEscaped() + QStringLiteral("<br>");
    html += QStringLiteral("Към дата: %1</p>").arg(formatDate(report.date));

    html += QStringLiteral("<table width=\"100%\" border=\"1\" cellspacing=\"0\" cellpadding=\"3\">");
    // <thead> -> при печат на няколко страници заглавният ред се повтаря на всяка.
    html += QStringLiteral("<thead><tr>");
    for (const QString &header : report.headers)
        html += QStringLiteral("<th>%1</th>").arg(header.toHtmlEscaped());
    html += QStringLiteral("</tr></thead>");

    for (const QStringList &row : report.rows) {
        html += QStringLiteral("<tr>");
        for (int column = 0; column < row.size(); ++column) {
            const bool numeric = report.numericColumns.contains(column);
            const bool alert = column == report.alertColumn && row.at(column).toInt() > 0;
            QString cell = row.at(column).toHtmlEscaped();
            if (alert)
                cell = QStringLiteral("<font color=\"#B03030\"><b>%1</b></font>").arg(cell);
            html += numeric ? QStringLiteral("<td align=\"right\">") : QStringLiteral("<td>");
            html += cell + QStringLiteral("</td>");
        }
        html += QStringLiteral("</tr>");
    }
    html += QStringLiteral("</table>");

    if (report.rows.isEmpty())
        html += QStringLiteral("<p><i>Няма данни по зададените критерии.</i></p>");
    if (!report.summary.isEmpty())
        html += QStringLiteral("<p><b>%1</b></p>").arg(report.summary.toHtmlEscaped());

    html += QStringLiteral("</body></html>");
    return html;
}

QString suggestedFileName(const Report &report, const QString &extension)
{
    return QStringLiteral("%1-%2.%3").arg(report.fileStem, report.date.toString(Qt::ISODate), extension);
}

} // namespace ReportExport
