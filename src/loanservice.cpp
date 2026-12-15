#include "loanservice.h"

#include "loanrules.h"
#include "materialrepository.h"
#include "readerrepository.h"
#include "sqlutil.h"

#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>

using SqlUtil::dateFromSql;
using SqlUtil::dateToSql;
using SqlUtil::setError;

namespace {

QString formatDate(const QDate &date)
{
    return date.toString(QStringLiteral("dd.MM.yyyy"));
}

const QString kLoanColumns = QStringLiteral(
    "SELECT l.id, l.material_id, l.reader_id, l.loan_date, l.due_date, l.return_date, l.renewal_count");

Loan readLoan(const QSqlQuery &query)
{
    Loan loan;
    loan.id = query.value(QStringLiteral("id")).toInt();
    loan.materialId = query.value(QStringLiteral("material_id")).toInt();
    loan.readerId = query.value(QStringLiteral("reader_id")).toInt();
    loan.loanDate = dateFromSql(query.value(QStringLiteral("loan_date")));
    loan.dueDate = dateFromSql(query.value(QStringLiteral("due_date")));
    loan.returnDate = dateFromSql(query.value(QStringLiteral("return_date")));
    loan.renewalCount = query.value(QStringLiteral("renewal_count")).toInt();
    return loan;
}

} // namespace

// ---------------------------------------------------------------------
// Заемане
// ---------------------------------------------------------------------

bool LoanService::canLend(int materialId, int readerId, const QDate &today, QString *errorMessage) const
{
    // Проверките са подредени от "материала" към "читателя", а съобщенията
    // казват на библиотекаря какво да направи.

    const std::optional<Material> material = MaterialRepository().findById(materialId);
    if (!material) {
        setError(errorMessage, QStringLiteral("Няма такъв материал."));
        return false;
    }

    // БП-8: изгубен или бракуван материал не се заема.
    if (material->status != MaterialStatus::Active) {
        setError(errorMessage, QStringLiteral("„%1“ е отписан (%2) и не може да бъде зает.")
                                   .arg(material->title, MaterialStatus::displayName(material->status).toLower()));
        return false;
    }

    // БП-1: вече зает материал не се заема повторно.
    if (const std::optional<Loan> active = activeLoanForMaterial(materialId)) {
        setError(errorMessage, QStringLiteral("„%1“ (инв. № %2) вече е зает. Срок за връщане: %3.")
                                   .arg(material->title, material->inventoryNo, formatDate(active->dueDate)));
        return false;
    }

    const std::optional<Reader> reader = ReaderRepository().findById(readerId);
    if (!reader) {
        setError(errorMessage, QStringLiteral("Няма такъв читател."));
        return false;
    }

    // БП-13: анонимизираният читател вече "не съществува".
    if (reader->isAnonymized()) {
        setError(errorMessage, QStringLiteral("Читателят е анонимизиран и не може да заема."));
        return false;
    }

    // БП-10: първо да върне просрочените.
    const int overdue = overdueLoanCount(readerId, today);
    if (overdue > 0) {
        setError(errorMessage, QStringLiteral(
                     "%1 има %2 просрочен(и) материал(а).\n"
                     "Нови заемания са възможни след връщането им.")
                     .arg(reader->fullName()).arg(overdue));
        return false;
    }

    // БП-9: лимит на едновременните заемания.
    const int active = activeLoanCount(readerId);
    if (active >= LoanRules::MaxActiveLoans) {
        setError(errorMessage, QStringLiteral(
                     "%1 вече има %2 заети материала - това е максимумът.\n"
                     "Нови заемания са възможни след връщане.")
                     .arg(reader->fullName()).arg(active));
        return false;
    }

    return true;
}

std::optional<int> LoanService::lend(int materialId, int readerId, const QDate &today, QString *errorMessage) const
{
    // Проверката и записът са в една транзакция: между "свободен ли е?"
    // и INSERT никой друг не може да запише заемане на същия материал.
    // (Частичният уникален индекс в базата е допълнителната защита.)
    QSqlDatabase db = QSqlDatabase::database();
    db.transaction();

    if (!canLend(materialId, readerId, today, errorMessage)) {
        db.rollback();
        return std::nullopt;
    }

    const Material material = *MaterialRepository().findById(materialId);
    const QDate due = LoanRules::dueDate(material.type, today);

    QSqlQuery query;
    query.prepare(QStringLiteral(
        "INSERT INTO loans (material_id, reader_id, loan_date, due_date) VALUES (?, ?, ?, ?)"));
    query.addBindValue(materialId);
    query.addBindValue(readerId);
    query.addBindValue(dateToSql(today));
    query.addBindValue(dateToSql(due));
    if (!query.exec()) {
        setError(errorMessage, QStringLiteral("Заемането не е записано:\n%1").arg(query.lastError().text()));
        db.rollback();
        return std::nullopt;
    }
    const int loanId = query.lastInsertId().toInt();

    if (!db.commit()) {
        setError(errorMessage, QStringLiteral("Заемането не е записано:\n%1").arg(db.lastError().text()));
        return std::nullopt;
    }
    return loanId;
}

// ---------------------------------------------------------------------
// Връщане
// ---------------------------------------------------------------------

std::optional<int> LoanService::returnLoan(int loanId, const QDate &returnDate, const QDate &today,
                                           QString *errorMessage) const
{
    const std::optional<Loan> loan = findById(loanId);
    if (!loan) {
        setError(errorMessage, QStringLiteral("Няма такова заемане."));
        return std::nullopt;
    }
    if (loan->isReturned()) {
        setError(errorMessage, QStringLiteral("Материалът вече е върнат на %1.").arg(formatDate(loan->returnDate)));
        return std::nullopt;
    }
    if (!returnDate.isValid()) {
        setError(errorMessage, QStringLiteral("Невалидна дата на връщане."));
        return std::nullopt;
    }
    // БП-2: не преди заемането. И не в бъдещето - отбелязваме само станало връщане.
    if (returnDate < loan->loanDate) {
        setError(errorMessage, QStringLiteral("Датата на връщане (%1) е преди датата на заемане (%2).")
                                   .arg(formatDate(returnDate), formatDate(loan->loanDate)));
        return std::nullopt;
    }
    if (returnDate > today) {
        setError(errorMessage, QStringLiteral("Датата на връщане не може да е в бъдещето."));
        return std::nullopt;
    }

    QSqlQuery query;
    // "AND return_date IS NULL" - защита, ако междувременно е върнат от друго място.
    query.prepare(QStringLiteral("UPDATE loans SET return_date = ? WHERE id = ? AND return_date IS NULL"));
    query.addBindValue(dateToSql(returnDate));
    query.addBindValue(loanId);
    if (!query.exec() || query.numRowsAffected() != 1) {
        setError(errorMessage, QStringLiteral("Връщането не е записано:\n%1").arg(query.lastError().text()));
        return std::nullopt;
    }

    // БП-4: просрочието се изчислява, не се пази - винаги може да се
    // получи отново от due_date и return_date.
    return LoanRules::overdueDays(loan->dueDate, returnDate);
}

// ---------------------------------------------------------------------
// Подновяване
// ---------------------------------------------------------------------

std::optional<QDate> LoanService::renew(int loanId, const QDate &today, QString *errorMessage) const
{
    const std::optional<Loan> loan = findById(loanId);
    if (!loan) {
        setError(errorMessage, QStringLiteral("Няма такова заемане."));
        return std::nullopt;
    }
    if (loan->isReturned()) {
        setError(errorMessage, QStringLiteral("Материалът вече е върнат - няма какво да се подновява."));
        return std::nullopt;
    }
    // БП-11: просрочено заемане не се подновява - първо се връща.
    if (LoanRules::overdueDays(loan->dueDate, today) > 0) {
        setError(errorMessage, QStringLiteral(
                     "Срокът е изтекъл на %1. Просрочено заемане не може да бъде подновено.")
                     .arg(formatDate(loan->dueDate)));
        return std::nullopt;
    }
    if (loan->renewalCount >= LoanRules::MaxRenewals) {
        setError(errorMessage, QStringLiteral("Заемането вече е подновявано %1 пъти - това е максимумът.")
                                   .arg(loan->renewalCount));
        return std::nullopt;
    }

    const std::optional<Material> material = MaterialRepository().findById(loan->materialId);
    const QDate newDue = LoanRules::dueDate(material ? material->type : QString(), today);

    QSqlQuery query;
    query.prepare(QStringLiteral(
        "UPDATE loans SET due_date = ?, renewal_count = renewal_count + 1"
        " WHERE id = ? AND return_date IS NULL"));
    query.addBindValue(dateToSql(newDue));
    query.addBindValue(loanId);
    if (!query.exec() || query.numRowsAffected() != 1) {
        setError(errorMessage, QStringLiteral("Подновяването не е записано:\n%1").arg(query.lastError().text()));
        return std::nullopt;
    }
    return newDue;
}

// ---------------------------------------------------------------------
// Четене
// ---------------------------------------------------------------------

std::optional<Loan> LoanService::findById(int loanId) const
{
    QSqlQuery query;
    query.prepare(kLoanColumns + QStringLiteral(" FROM loans l WHERE l.id = ?"));
    query.addBindValue(loanId);
    if (query.exec() && query.next())
        return readLoan(query);
    return std::nullopt;
}

std::optional<Loan> LoanService::activeLoanForMaterial(int materialId) const
{
    QSqlQuery query;
    query.prepare(kLoanColumns + QStringLiteral(" FROM loans l WHERE l.material_id = ? AND l.return_date IS NULL"));
    query.addBindValue(materialId);
    if (query.exec() && query.next())
        return readLoan(query);
    return std::nullopt;
}

QList<LoanListItem> LoanService::search(const LoanFilter &filter, const QDate &today, QString *errorMessage) const
{
    QString sql = kLoanColumns + QStringLiteral(
        ", m.inventory_no, m.title, r.reader_no, r.first_name, r.last_name"
        " FROM loans l"
        " JOIN materials m ON m.id = l.material_id"
        " JOIN readers r ON r.id = l.reader_id");

    // "WHERE 1 = 1" е винаги вярно - така всяко следващо условие
    // се добавя просто с " AND ...", без да се гледа дали е първото.
    sql += QStringLiteral(" WHERE 1 = 1");
    QVariantList values;
    switch (filter.status) {
    case LoanFilter::Status::Active:
        sql += QStringLiteral(" AND l.return_date IS NULL");
        break;
    case LoanFilter::Status::Overdue:
        sql += QStringLiteral(" AND l.return_date IS NULL AND l.due_date < ?");
        values << dateToSql(today);
        break;
    case LoanFilter::Status::Returned:
        sql += QStringLiteral(" AND l.return_date IS NOT NULL");
        break;
    case LoanFilter::Status::All:
        break;
    }
    if (filter.readerId > 0) {
        sql += QStringLiteral(" AND l.reader_id = ?");
        values << filter.readerId;
    }
    // Невърнатите първо (по срок - най-спешните отгоре), после върнатите
    // (най-скоро върнатите отгоре). CASE дава NULL за върнатите, така че
    // при тях подреждането решава само return_date DESC.
    sql += QStringLiteral(" ORDER BY l.return_date IS NOT NULL,"
                          " CASE WHEN l.return_date IS NULL THEN l.due_date END,"
                          " l.return_date DESC");

    QSqlQuery query;
    query.prepare(sql);
    for (const QVariant &value : values)
        query.addBindValue(value);

    QList<LoanListItem> result;
    if (!query.exec()) {
        setError(errorMessage, query.lastError().text());
        return result;
    }

    const QString text = filter.text.trimmed();
    while (query.next()) {
        LoanListItem item;
        item.loan = readLoan(query);
        item.inventoryNo = query.value(QStringLiteral("inventory_no")).toString();
        item.title = query.value(QStringLiteral("title")).toString();
        item.readerNo = query.value(QStringLiteral("reader_no")).toString();
        item.readerName = query.value(QStringLiteral("first_name")).toString() + QLatin1Char(' ')
                          + query.value(QStringLiteral("last_name")).toString();
        item.overdueDays = LoanRules::overdueDays(
            item.loan.dueDate, item.loan.isReturned() ? item.loan.returnDate : today);

        const bool matches = text.isEmpty()
                             || item.title.contains(text, Qt::CaseInsensitive)
                             || item.inventoryNo.contains(text, Qt::CaseInsensitive)
                             || item.readerNo.contains(text, Qt::CaseInsensitive)
                             || item.readerName.contains(text, Qt::CaseInsensitive);
        if (matches)
            result.append(item);
    }
    return result;
}

int LoanService::activeLoanCount(int readerId) const
{
    QSqlQuery query;
    query.prepare(QStringLiteral("SELECT COUNT(*) FROM loans WHERE reader_id = ? AND return_date IS NULL"));
    query.addBindValue(readerId);
    return (query.exec() && query.next()) ? query.value(0).toInt() : 0;
}

int LoanService::overdueLoanCount(int readerId, const QDate &today) const
{
    QSqlQuery query;
    query.prepare(QStringLiteral(
        "SELECT COUNT(*) FROM loans WHERE reader_id = ? AND return_date IS NULL AND due_date < ?"));
    query.addBindValue(readerId);
    query.addBindValue(dateToSql(today));
    return (query.exec() && query.next()) ? query.value(0).toInt() : 0;
}
