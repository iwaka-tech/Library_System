#include "reportservice.h"

#include "loanrules.h"
#include "material.h"
#include "sqlutil.h"

#include <QSet>
#include <QSqlError>
#include <QSqlQuery>

using SqlUtil::dateFromSql;
using SqlUtil::dateToSql;
using SqlUtil::setError;

// Бележка за подреждането (ORDER BY): SQLite сравнява текста по Unicode
// кодовете на буквите. Българската азбука е в Unicode в същия ред
// (А, Б, В … Ю, Я), така че имена и заглавия, започващи с главна буква,
// се подреждат правилно.

namespace {

QString formatDate(const QDate &date)
{
    return date.toString(QStringLiteral("dd.MM.yyyy"));
}

// Наличност на материал: свободен или до кога е зает.
QString availability(const QVariant &activeDueDate)
{
    if (activeDueDate.isNull())
        return QStringLiteral("Свободен");
    return QStringLiteral("Зает до %1").arg(formatDate(dateFromSql(activeDueDate)));
}

// Година 0/NULL = неизвестна -> празна клетка.
QString yearText(const QVariant &year)
{
    return year.isNull() ? QString() : QString::number(year.toInt());
}

bool execOrFail(QSqlQuery &query, QString *errorMessage)
{
    if (query.exec())
        return true;
    setError(errorMessage, QStringLiteral("Справката не може да бъде изготвена:\n%1").arg(query.lastError().text()));
    return false;
}

// Общата част на двете справки за материали. LEFT JOIN към loans с условие
// "return_date IS NULL" намира текущото заемане, ако има такова. Понеже
// частичният уникален индекс позволява най-много ЕДНО невърнато заемане
// на материал, редовете не се дублират.
const QString kMaterialSelect = QStringLiteral(
    "SELECT m.inventory_no, m.type, m.title, m.author, m.year, m.location,"
    "       c.name AS category_name, l.due_date AS active_due_date"
    " FROM materials m"
    " LEFT JOIN categories c ON c.id = m.category_id"
    " LEFT JOIN loans l ON l.material_id = m.id AND l.return_date IS NULL"
    " WHERE m.status = ?");

const QString kNoCategory = QStringLiteral("(без категория)");

} // namespace

// ---------------------------------------------------------------------
// ФИ-7: материали по категория
// ---------------------------------------------------------------------

Report ReportService::materialsByCategory(int categoryId, const QDate &today, QString *errorMessage) const
{
    Report report;
    report.title = QStringLiteral("Материали по категория");
    report.date = today;
    report.fileStem = QStringLiteral("materiali-po-kategoriya");
    report.headers = {QStringLiteral("Категория"), QStringLiteral("Инв. №"), QStringLiteral("Вид"),
                      QStringLiteral("Заглавие"), QStringLiteral("Автор"), QStringLiteral("Година"),
                      QStringLiteral("Местоположение"), QStringLiteral("Наличност")};
    report.numericColumns = {5};

    QSqlQuery query;
    if (categoryId > 0) {
        // Името на категорията е нужно за заглавието, дори да няма материали в нея.
        query.prepare(QStringLiteral("SELECT name FROM categories WHERE id = ?"));
        query.addBindValue(categoryId);
        if (!execOrFail(query, errorMessage))
            return report;
        if (!query.next()) {
            setError(errorMessage, QStringLiteral("Няма такава категория."));
            return report;
        }
        report.criteria = QStringLiteral("Категория: %1").arg(query.value(0).toString());
    } else {
        report.criteria = QStringLiteral("Всички категории");
    }

    QString sql = kMaterialSelect;
    if (categoryId > 0)
        sql += QStringLiteral(" AND m.category_id = ?");
    // "c.name IS NULL" е 0 или 1 - материалите без категория отиват най-накрая.
    sql += QStringLiteral(" ORDER BY c.name IS NULL, c.name, m.title, m.inventory_no");

    query.prepare(sql);
    query.addBindValue(MaterialStatus::Active);
    if (categoryId > 0)
        query.addBindValue(categoryId);
    if (!execOrFail(query, errorMessage))
        return report;

    while (query.next()) {
        const QVariant category = query.value(QStringLiteral("category_name"));
        report.rows.append({
            category.isNull() ? kNoCategory : category.toString(),
            query.value(QStringLiteral("inventory_no")).toString(),
            MaterialType::displayName(query.value(QStringLiteral("type")).toString()),
            query.value(QStringLiteral("title")).toString(),
            query.value(QStringLiteral("author")).toString(),
            yearText(query.value(QStringLiteral("year"))),
            query.value(QStringLiteral("location")).toString(),
            availability(query.value(QStringLiteral("active_due_date"))),
        });
    }
    report.summary = QStringLiteral("Материали: %1").arg(report.rowCount());
    return report;
}

// ---------------------------------------------------------------------
// ФИ-8: материали от автор
// ---------------------------------------------------------------------

Report ReportService::materialsByAuthor(const QString &author, const QDate &today, QString *errorMessage) const
{
    const QString text = author.trimmed();

    Report report;
    report.title = QStringLiteral("Материали от автор");
    report.criteria = text.isEmpty() ? QStringLiteral("Всички автори")
                                     : QStringLiteral("Автор: „%1“").arg(text);
    report.date = today;
    report.fileStem = QStringLiteral("materiali-po-avtor");
    report.headers = {QStringLiteral("Автор"), QStringLiteral("Заглавие"), QStringLiteral("Година"),
                      QStringLiteral("Вид"), QStringLiteral("Категория"), QStringLiteral("Инв. №"),
                      QStringLiteral("Наличност")};
    report.numericColumns = {2};

    QSqlQuery query;
    query.prepare(kMaterialSelect + QStringLiteral(
        " AND m.author IS NOT NULL ORDER BY m.author, m.title, m.inventory_no"));
    query.addBindValue(MaterialStatus::Active);
    if (!execOrFail(query, errorMessage))
        return report;

    QSet<QString> authorsFound;
    while (query.next()) {
        const QString rowAuthor = query.value(QStringLiteral("author")).toString();
        // Филтърът е в C++, защото LIKE в SQLite не разпознава "в" и "В" като
        // една буква (вж. и търсенето в MaterialRepository).
        if (!text.isEmpty() && !rowAuthor.contains(text, Qt::CaseInsensitive))
            continue;

        authorsFound.insert(rowAuthor);
        const QVariant category = query.value(QStringLiteral("category_name"));
        report.rows.append({
            rowAuthor,
            query.value(QStringLiteral("title")).toString(),
            yearText(query.value(QStringLiteral("year"))),
            MaterialType::displayName(query.value(QStringLiteral("type")).toString()),
            category.isNull() ? kNoCategory : category.toString(),
            query.value(QStringLiteral("inventory_no")).toString(),
            availability(query.value(QStringLiteral("active_due_date"))),
        });
    }
    report.summary = QStringLiteral("Материали: %1 · Автори: %2").arg(report.rowCount()).arg(authorsFound.size());
    return report;
}

// ---------------------------------------------------------------------
// ФИ-9: читатели с текущо заети материали
// ---------------------------------------------------------------------

Report ReportService::readersWithLoans(const QDate &today, QString *errorMessage) const
{
    Report report;
    report.title = QStringLiteral("Читатели с текущо заети материали");
    report.date = today;
    report.fileStem = QStringLiteral("chitateli-sas-zaeti-materiali");
    report.headers = {QStringLiteral("Чит. №"), QStringLiteral("Читател"), QStringLiteral("Телефон"),
                      QStringLiteral("Инв. №"), QStringLiteral("Заглавие"), QStringLiteral("Заето на"),
                      QStringLiteral("Срок"), QStringLiteral("Просрочие (дни)")};
    report.numericColumns = {7};
    report.alertColumn = 7;

    QSqlQuery query;
    query.prepare(QStringLiteral(
        "SELECT r.reader_no, r.first_name, r.last_name, r.phone,"
        "       m.inventory_no, m.title, l.loan_date, l.due_date"
        " FROM loans l"
        " JOIN readers r ON r.id = l.reader_id"
        " JOIN materials m ON m.id = l.material_id"
        " WHERE l.return_date IS NULL"
        " ORDER BY r.last_name, r.first_name, r.reader_no, l.due_date"));
    if (!execOrFail(query, errorMessage))
        return report;

    QSet<QString> readers;
    while (query.next()) {
        const QString readerNo = query.value(QStringLiteral("reader_no")).toString();
        const QDate dueDate = dateFromSql(query.value(QStringLiteral("due_date")));
        readers.insert(readerNo);
        report.rows.append({
            readerNo,
            query.value(QStringLiteral("first_name")).toString() + QLatin1Char(' ')
                + query.value(QStringLiteral("last_name")).toString(),
            query.value(QStringLiteral("phone")).toString(),
            query.value(QStringLiteral("inventory_no")).toString(),
            query.value(QStringLiteral("title")).toString(),
            formatDate(dateFromSql(query.value(QStringLiteral("loan_date")))),
            formatDate(dueDate),
            QString::number(LoanRules::overdueDays(dueDate, today)),
        });
    }
    report.summary = QStringLiteral("Читатели: %1 · Заети материали: %2").arg(readers.size()).arg(report.rowCount());
    return report;
}

// ---------------------------------------------------------------------
// ФИ-10: просрочени заемания
// ---------------------------------------------------------------------

Report ReportService::overdueLoans(const QDate &today, QString *errorMessage) const
{
    Report report;
    report.title = QStringLiteral("Просрочени заемания");
    report.date = today;
    report.fileStem = QStringLiteral("prosrocheni-zaemaniya");
    report.headers = {QStringLiteral("Чит. №"), QStringLiteral("Читател"), QStringLiteral("Телефон"),
                      QStringLiteral("Имейл"), QStringLiteral("Инв. №"), QStringLiteral("Заглавие"),
                      QStringLiteral("Срок"), QStringLiteral("Просрочие (дни)")};
    report.numericColumns = {7};
    report.alertColumn = 7;

    QSqlQuery query;
    // Същото условие като в LoanService: просрочено = невърнато и срокът е
    // ПРЕДИ днес (в деня на срока още не е просрочено).
    query.prepare(QStringLiteral(
        "SELECT r.reader_no, r.first_name, r.last_name, r.phone, r.email,"
        "       m.inventory_no, m.title, l.due_date"
        " FROM loans l"
        " JOIN readers r ON r.id = l.reader_id"
        " JOIN materials m ON m.id = l.material_id"
        " WHERE l.return_date IS NULL AND l.due_date < ?"
        " ORDER BY l.due_date, r.last_name, r.first_name"));
    query.addBindValue(dateToSql(today));
    if (!execOrFail(query, errorMessage))
        return report;

    QSet<QString> readers;
    while (query.next()) {
        const QString readerNo = query.value(QStringLiteral("reader_no")).toString();
        const QDate dueDate = dateFromSql(query.value(QStringLiteral("due_date")));
        readers.insert(readerNo);
        report.rows.append({
            readerNo,
            query.value(QStringLiteral("first_name")).toString() + QLatin1Char(' ')
                + query.value(QStringLiteral("last_name")).toString(),
            query.value(QStringLiteral("phone")).toString(),
            query.value(QStringLiteral("email")).toString(),
            query.value(QStringLiteral("inventory_no")).toString(),
            query.value(QStringLiteral("title")).toString(),
            formatDate(dueDate),
            QString::number(LoanRules::overdueDays(dueDate, today)),
        });
    }
    report.summary = QStringLiteral("Просрочени заемания: %1 · Читатели: %2").arg(report.rowCount()).arg(readers.size());
    return report;
}

// ---------------------------------------------------------------------

QStringList ReportService::authors() const
{
    QSqlQuery query;
    query.prepare(QStringLiteral(
        "SELECT DISTINCT author FROM materials WHERE author IS NOT NULL AND status = ? ORDER BY author"));
    query.addBindValue(MaterialStatus::Active);
    QStringList result;
    if (query.exec()) {
        while (query.next())
            result << query.value(0).toString();
    }
    return result;
}
