#include "catalogimport.h"

#include "categoryrepository.h"
#include "editionrepository.h"
#include "reportexport.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QSet>
#include <QStringDecoder>

namespace {

void setError(QString *errorMessage, const QString &text)
{
    if (errorMessage)
        *errorMessage = text;
}

// Windows-1251 -> Unicode за байтовете 0x80..0xBF (0xC0..0xFF са А..я подред).
const char16_t kCp1251High[64] = {
    0x0402, 0x0403, 0x201A, 0x0453, 0x201E, 0x2026, 0x2020, 0x2021, 0x20AC, 0x2030, 0x0409, 0x2039, 0x040A, 0x040C, 0x040B, 0x040F,
    0x0452, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0xFFFD, 0x2122, 0x0459, 0x203A, 0x045A, 0x045C, 0x045B, 0x045F,
    0x00A0, 0x040E, 0x045E, 0x0408, 0x00A4, 0x0490, 0x00A6, 0x00A7, 0x0401, 0x00A9, 0x0404, 0x00AB, 0x00AC, 0x00AD, 0x00AE, 0x0407,
    0x00B0, 0x00B1, 0x0406, 0x0456, 0x0491, 0x00B5, 0x00B6, 0x00B7, 0x0451, 0x2116, 0x0454, 0x00BB, 0x0458, 0x0405, 0x0455, 0x0457,
};

QString fromCp1251(const QByteArray &bytes)
{
    QString text;
    text.reserve(bytes.size());
    for (const char c : bytes) {
        const uchar b = uchar(c);
        if (b < 0x80)
            text += QChar(b);
        else if (b < 0xC0)
            text += QChar(kCp1251High[b - 0x80]);
        else
            text += QChar(char16_t(0x0410 + (b - 0xC0)));
    }
    return text;
}

// Име на колона (на български или английски) -> вътрешен ключ.
QString columnKey(const QString &header)
{
    static const QHash<QString, QString> names = {
        {QStringLiteral("файл"), QStringLiteral("file")},       {QStringLiteral("file"), QStringLiteral("file")},
        {QStringLiteral("заглавие"), QStringLiteral("title")},  {QStringLiteral("title"), QStringLiteral("title")},
        {QStringLiteral("автор"), QStringLiteral("author")},    {QStringLiteral("author"), QStringLiteral("author")},
        {QStringLiteral("категория"), QStringLiteral("category")}, {QStringLiteral("category"), QStringLiteral("category")},
        {QStringLiteral("година"), QStringLiteral("year")},     {QStringLiteral("year"), QStringLiteral("year")},
        {QStringLiteral("isbn"), QStringLiteral("isbn")},       {QStringLiteral("issn"), QStringLiteral("isbn")},
        {QStringLiteral("издател"), QStringLiteral("publisher")}, {QStringLiteral("publisher"), QStringLiteral("publisher")},
        {QStringLiteral("език"), QStringLiteral("language")},   {QStringLiteral("language"), QStringLiteral("language")},
        {QStringLiteral("описание"), QStringLiteral("description")}, {QStringLiteral("description"), QStringLiteral("description")},
    };
    return names.value(header.trimmed().toLower());
}

} // namespace

QString CatalogImport::decode(const QByteArray &bytes)
{
    QByteArray data = bytes;
    if (data.startsWith("\xEF\xBB\xBF"))
        data.remove(0, 3);
    QStringDecoder utf8(QStringDecoder::Utf8);
    const QString text = utf8.decode(data);
    return utf8.hasError() ? fromCp1251(data) : text;
}

QChar CatalogImport::detectDelimiter(const QString &headerLine)
{
    return headerLine.count(QLatin1Char(',')) > headerLine.count(QLatin1Char(';')) ? QLatin1Char(',') : QLatin1Char(';');
}

QList<QStringList> CatalogImport::parseCsv(const QString &text, QChar delimiter)
{
    QList<QStringList> rows;
    QStringList row;
    QString field;
    bool inQuotes = false;
    bool rowHasData = false;
    for (int i = 0; i < text.size(); ++i) {
        const QChar c = text.at(i);
        if (inQuotes) {
            if (c == QLatin1Char('"')) {
                if (i + 1 < text.size() && text.at(i + 1) == QLatin1Char('"')) {
                    field += QLatin1Char('"'); // "" в кавички = една кавичка
                    ++i;
                } else {
                    inQuotes = false;
                }
            } else {
                field += c; // вкл. нов ред - той е част от полето
            }
        } else if (c == QLatin1Char('"') && field.isEmpty()) {
            inQuotes = true;
            rowHasData = true;
        } else if (c == delimiter) {
            row << field;
            field.clear();
            rowHasData = true;
        } else if (c == QLatin1Char('\n') || c == QLatin1Char('\r')) {
            if (c == QLatin1Char('\r') && i + 1 < text.size() && text.at(i + 1) == QLatin1Char('\n'))
                ++i;
            if (rowHasData || !field.isEmpty()) {
                row << field;
                rows << row;
            }
            row.clear();
            field.clear();
            rowHasData = false;
        } else {
            field += c;
            rowHasData = true;
        }
    }
    if (rowHasData || !field.isEmpty()) {
        row << field;
        rows << row;
    }
    return rows;
}

QList<ImportRow> CatalogImport::preview(const QString &csvPath, const EditionRepository &repository,
                                        QString *errorMessage)
{
    QFile file(csvPath);
    if (!file.open(QIODevice::ReadOnly)) {
        setError(errorMessage, QStringLiteral("Файлът не може да бъде отворен:\n%1").arg(file.errorString()));
        return {};
    }
    if (file.size() > 20 * 1024 * 1024) {
        setError(errorMessage, QStringLiteral("CSV файлът е твърде голям (най-много 20 MB)."));
        return {};
    }
    const QString text = decode(file.readAll());
    const QChar delimiter = detectDelimiter(text.section(QLatin1Char('\n'), 0, 0));
    const QList<QStringList> table = parseCsv(text, delimiter);
    if (table.isEmpty()) {
        setError(errorMessage, QStringLiteral("CSV файлът е празен."));
        return {};
    }

    // Коя колона какво е.
    QHash<QString, int> column;
    for (int i = 0; i < table.first().size(); ++i) {
        const QString key = columnKey(table.first().at(i));
        if (!key.isEmpty() && !column.contains(key))
            column.insert(key, i);
    }
    if (!column.contains(QStringLiteral("file"))) {
        setError(errorMessage, QStringLiteral("Липсва колона „файл“ (или „file“) в първия ред.\n"
                                              "Първият ред трябва да съдържа имената на колоните."));
        return {};
    }

    QHash<QString, int> existingCategories; // име с малки букви -> id
    for (const Category &c : CategoryRepository().all())
        existingCategories.insert(c.name.toLower(), c.id);

    const QDir baseDir = QFileInfo(csvPath).absoluteDir();
    QSet<QString> seenHashes; // един и същ файл два пъти в CSV
    QList<ImportRow> rows;
    for (int r = 1; r < table.size(); ++r) {
        const QStringList &cells = table.at(r);
        auto cell = [&](const QString &key) {
            return column.contains(key) ? cells.value(column.value(key)).trimmed() : QString();
        };
        ImportRow row;
        row.line = r + 1;
        const QString fileCell = cell(QStringLiteral("file"));
        if (fileCell.isEmpty()) {
            row.error = QStringLiteral("Не е посочен файл.");
            rows << row;
            continue;
        }
        // Относителен път = спрямо папката на CSV файла.
        row.sourcePath = QDir::cleanPath(baseDir.absoluteFilePath(fileCell));
        row.edition.fileName = QFileInfo(row.sourcePath).fileName();
        if (!QFileInfo::exists(row.sourcePath)) {
            row.error = QStringLiteral("Файлът не е намерен: %1").arg(QDir::toNativeSeparators(row.sourcePath));
            rows << row;
            continue;
        }
        QString error;
        const auto prepared = repository.prepareFromFile(row.sourcePath, &error);
        if (!prepared) {
            row.error = error;
            rows << row;
            continue;
        }
        row.edition = *prepared;
        if (seenHashes.contains(prepared->sha256)) {
            row.error = QStringLiteral("Същият файл вече е по-горе в списъка.");
            rows << row;
            continue;
        }
        seenHashes.insert(prepared->sha256);

        // Попълненото в CSV е по-важно от прочетеното от файла.
        auto override = [&](const QString &key, QString &target) {
            const QString value = cell(key);
            if (!value.isEmpty())
                target = value;
        };
        override(QStringLiteral("title"), row.edition.title);
        override(QStringLiteral("author"), row.edition.author);
        override(QStringLiteral("isbn"), row.edition.isbn);
        override(QStringLiteral("publisher"), row.edition.publisher);
        override(QStringLiteral("language"), row.edition.language);
        override(QStringLiteral("description"), row.edition.description);
        const QString year = cell(QStringLiteral("year"));
        if (!year.isEmpty()) {
            bool ok = false;
            row.edition.year = year.toInt(&ok);
            if (!ok)
                row.error = QStringLiteral("Годината „%1“ не е число.").arg(year);
        }
        row.categoryName = cell(QStringLiteral("category")).simplified();
        if (!row.categoryName.isEmpty()) {
            const auto found = existingCategories.constFind(row.categoryName.toLower());
            if (found != existingCategories.constEnd())
                row.edition.categoryId = found.value();
            else
                row.newCategory = true;
        }
        if (row.error.isEmpty())
            EditionRepository::validate(row.edition, &row.error);
        rows << row;
    }
    if (rows.isEmpty())
        setError(errorMessage, QStringLiteral("В CSV файла няма редове с данни (само заглавен ред)."));
    return rows;
}

int CatalogImport::importRows(QList<ImportRow> &rows, const EditionRepository &repository)
{
    QHash<QString, int> createdCategories; // за да не се създава една категория два пъти
    CategoryRepository categories;
    int imported = 0;
    for (ImportRow &row : rows) {
        if (!row.error.isEmpty())
            continue;
        if (row.newCategory) {
            const QString key = row.categoryName.toLower();
            if (!createdCategories.contains(key)) {
                Category category{0, row.categoryName};
                QString error;
                if (!categories.insert(category, &error)) {
                    row.error = error;
                    continue;
                }
                createdCategories.insert(key, category.id);
            }
            row.edition.categoryId = createdCategories.value(key);
        }
        QString error;
        if (repository.insert(row.edition, row.sourcePath, &error))
            ++imported;
        else
            row.error = error;
    }
    return imported;
}

QString CatalogImport::templateCsv(QChar delimiter)
{
    const QList<QStringList> rows = {
        {QStringLiteral("файл"), QStringLiteral("заглавие"), QStringLiteral("автор"), QStringLiteral("категория"),
         QStringLiteral("година"), QStringLiteral("isbn"), QStringLiteral("издател"), QStringLiteral("език"),
         QStringLiteral("описание")},
        {QStringLiteral("Под игото.epub"), QStringLiteral("Под игото"), QStringLiteral("Иван Вазов"),
         QStringLiteral("Художествена литература"), QStringLiteral("1894"), QString(), QString(),
         QStringLiteral("bg"), QString()},
        {QStringLiteral("lekcii.pdf"), QStringLiteral("Лекции по химия"), QString(), QStringLiteral("Учебници"),
         QStringLiteral("2021"), QString(), QStringLiteral("Тракийски университет"), QStringLiteral("bg"),
         QStringLiteral("Лекции за 1 курс; включва упражнения, тестове")},
    };
    QString csv;
    for (const QStringList &row : rows) {
        QStringList fields;
        for (const QString &cell : row)
            fields << ReportExport::csvField(cell, delimiter); // кавички само където трябва
        csv += fields.join(delimiter) + QStringLiteral("\r\n");
    }
    return csv;
}
