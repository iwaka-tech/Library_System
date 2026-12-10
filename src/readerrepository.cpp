#include "readerrepository.h"

#include "sqlutil.h"

#include <QRegularExpression>
#include <QSqlError>
#include <QSqlQuery>

#include <algorithm>

using SqlUtil::dateFromSql;
using SqlUtil::dateToSql;
using SqlUtil::nullIfEmpty;
using SqlUtil::setError;

namespace {

const QString kSelectColumns = QStringLiteral(
    "SELECT r.id, r.reader_no, r.first_name, r.last_name, r.phone, r.email,"
    " r.registered_on, r.anonymized_on");

Reader readReader(const QSqlQuery &query)
{
    Reader r;
    r.id = query.value(QStringLiteral("id")).toInt();
    r.readerNo = query.value(QStringLiteral("reader_no")).toString();
    r.firstName = query.value(QStringLiteral("first_name")).toString();
    r.lastName = query.value(QStringLiteral("last_name")).toString();
    r.phone = query.value(QStringLiteral("phone")).toString();
    r.email = query.value(QStringLiteral("email")).toString();
    r.registeredOn = dateFromSql(query.value(QStringLiteral("registered_on")));
    r.anonymizedOn = dateFromSql(query.value(QStringLiteral("anonymized_on")));
    return r;
}

// Подава полетата в реда на колоните в INSERT/UPDATE заявките по-долу.
void bindFields(QSqlQuery &query, const Reader &r)
{
    query.addBindValue(r.readerNo.trimmed());
    query.addBindValue(r.firstName.trimmed());
    query.addBindValue(r.lastName.trimmed());
    query.addBindValue(nullIfEmpty(r.phone));
    query.addBindValue(nullIfEmpty(r.email));
    query.addBindValue(dateToSql(r.registeredOn.isValid() ? r.registeredOn : QDate::currentDate()));
}

} // namespace

bool ReaderRepository::validate(const Reader &reader, QString *errorMessage)
{
    if (reader.readerNo.trimmed().isEmpty()) {
        setError(errorMessage, QStringLiteral("Въведете читателски номер."));
        return false;
    }
    // "ANON-" е запазено за анонимизираните читатели (вж. anonymize()).
    if (reader.readerNo.trimmed().startsWith(QLatin1String("ANON-"), Qt::CaseInsensitive)) {
        setError(errorMessage, QStringLiteral("Номерата, започващи с „ANON-“, са запазени за системата."));
        return false;
    }
    if (reader.firstName.trimmed().isEmpty()) {
        setError(errorMessage, QStringLiteral("Въведете име."));
        return false;
    }
    if (reader.lastName.trimmed().isEmpty()) {
        setError(errorMessage, QStringLiteral("Въведете фамилия."));
        return false;
    }

    // Телефон: по желание. Ако е попълнен - само цифри, интервали, "+" (само
    // в началото), "-", "/" (02/123 456), скоби и от 6 до 15 цифри. Пълна
    // проверка на всички формати по света е невъзможна; целта е да хванем
    // очевидни грешки (напр. имейл, въведен в полето за телефон).
    const QString phone = reader.phone.trimmed();
    if (!phone.isEmpty()) {
        static const QRegularExpression allowed(QStringLiteral("^\\+?[0-9 ()/\\-]+$"));
        const qsizetype digits = std::count_if(phone.begin(), phone.end(),
                                               [](QChar c) { return c.isDigit(); });
        if (!allowed.match(phone).hasMatch() || digits < 6 || digits > 15) {
            setError(errorMessage, QStringLiteral(
                         "Телефонът „%1“ не е валиден.\n"
                         "Допустими са цифри, интервали, „+“, „-“, „/“ и скоби (6 до 15 цифри).").arg(phone));
            return false;
        }
    }

    // Имейл: по желание. Проверяваме основната форма "нещо@нещо.нещо"
    // без интервали. (Дали адресът съществува, не може да се провери.)
    const QString email = reader.email.trimmed();
    if (!email.isEmpty()) {
        static const QRegularExpression pattern(QStringLiteral("^[^@\\s]+@[^@\\s]+\\.[^@\\s]+$"));
        if (!pattern.match(email).hasMatch()) {
            setError(errorMessage, QStringLiteral("Имейлът „%1“ не е валиден.").arg(email));
            return false;
        }
    }

    if (reader.registeredOn.isValid() && reader.registeredOn > QDate::currentDate()) {
        setError(errorMessage, QStringLiteral("Датата на регистрация не може да е в бъдещето."));
        return false;
    }
    return true;
}

QList<ReaderListItem> ReaderRepository::search(const ReaderFilter &filter, QString *errorMessage) const
{
    // Броят на невърнатите и на просрочените заемания се изчислява с
    // подзаявки - не се пази отделно, за да не може да се разминат с loans.
    // Просрочено = невърнато и срокът е преди днешната дата.
    QString sql = kSelectColumns + QStringLiteral(
        ", (SELECT COUNT(*) FROM loans l WHERE l.reader_id = r.id AND l.return_date IS NULL)"
        "   AS active_loans"
        ", (SELECT COUNT(*) FROM loans l WHERE l.reader_id = r.id AND l.return_date IS NULL"
        "   AND l.due_date < ?) AS overdue_loans"
        " FROM readers r");
    if (!filter.includeAnonymized)
        sql += QStringLiteral(" WHERE r.anonymized_on IS NULL");

    QSqlQuery query;
    query.prepare(sql);
    query.addBindValue(dateToSql(QDate::currentDate()));

    QList<ReaderListItem> result;
    if (!query.exec()) {
        setError(errorMessage, query.lastError().text());
        return result;
    }

    // Търсене по текст в C++ - вж. обяснението в MaterialRepository::search
    // (LIKE в SQLite не работи без значение от регистъра за кирилица).
    const QString text = filter.text.trimmed();
    while (query.next()) {
        ReaderListItem item;
        item.reader = readReader(query);
        item.activeLoans = query.value(QStringLiteral("active_loans")).toInt();
        item.overdueLoans = query.value(QStringLiteral("overdue_loans")).toInt();

        const Reader &r = item.reader;
        const bool matches = text.isEmpty()
                             || r.fullName().contains(text, Qt::CaseInsensitive)
                             || r.lastName.contains(text, Qt::CaseInsensitive)
                             || r.readerNo.contains(text, Qt::CaseInsensitive)
                             || r.phone.contains(text)
                             || r.email.contains(text, Qt::CaseInsensitive);
        if (matches)
            result.append(item);
    }

    // По фамилия, после по име - по азбучния ред на езика.
    std::sort(result.begin(), result.end(), [](const ReaderListItem &a, const ReaderListItem &b) {
        const int byLastName = QString::localeAwareCompare(a.reader.lastName, b.reader.lastName);
        if (byLastName != 0)
            return byLastName < 0;
        return QString::localeAwareCompare(a.reader.firstName, b.reader.firstName) < 0;
    });
    return result;
}

std::optional<Reader> ReaderRepository::findById(int id) const
{
    QSqlQuery query;
    query.prepare(kSelectColumns + QStringLiteral(" FROM readers r WHERE r.id = ?"));
    query.addBindValue(id);
    if (query.exec() && query.next())
        return readReader(query);
    return std::nullopt;
}

std::optional<Reader> ReaderRepository::findByReaderNo(const QString &readerNo) const
{
    QSqlQuery query;
    query.prepare(kSelectColumns + QStringLiteral(" FROM readers r WHERE r.reader_no = ?"));
    query.addBindValue(readerNo.trimmed());
    if (query.exec() && query.next())
        return readReader(query);
    return std::nullopt;
}

QString ReaderRepository::suggestReaderNo() const
{
    QSqlQuery query(QStringLiteral("SELECT COALESCE(MAX(id), 0) FROM readers"));
    int next = query.next() ? query.value(0).toInt() + 1 : 1;

    // Номерът може да е зает (напр. ръчно въведен) - търсим първия свободен.
    QString candidate;
    do {
        candidate = QStringLiteral("R-%1").arg(next++, 5, 10, QLatin1Char('0')); // R-00042
    } while (readerNoTaken(candidate, 0));
    return candidate;
}

bool ReaderRepository::insert(Reader &reader, QString *errorMessage) const
{
    if (!validate(reader, errorMessage))
        return false;
    if (readerNoTaken(reader.readerNo.trimmed(), 0)) {
        setError(errorMessage, QStringLiteral("Вече има читател с номер „%1“.").arg(reader.readerNo.trimmed()));
        return false;
    }

    QSqlQuery query;
    query.prepare(QStringLiteral(
        "INSERT INTO readers (reader_no, first_name, last_name, phone, email, registered_on)"
        " VALUES (?, ?, ?, ?, ?, ?)"));
    bindFields(query, reader);
    if (!query.exec()) {
        setError(errorMessage, QStringLiteral("Читателят не е записан:\n%1").arg(query.lastError().text()));
        return false;
    }
    reader.id = query.lastInsertId().toInt();
    if (!reader.registeredOn.isValid())
        reader.registeredOn = QDate::currentDate();
    return true;
}

bool ReaderRepository::update(const Reader &reader, QString *errorMessage) const
{
    // Анонимизираният читател не може да се редактира - иначе личните
    // данни биха могли да бъдат въведени обратно.
    const std::optional<Reader> current = findById(reader.id);
    if (!current) {
        setError(errorMessage, QStringLiteral("Читателят вече не съществува."));
        return false;
    }
    if (current->isAnonymized()) {
        setError(errorMessage, QStringLiteral("Анонимизиран читател не може да бъде редактиран."));
        return false;
    }

    if (!validate(reader, errorMessage))
        return false;
    if (readerNoTaken(reader.readerNo.trimmed(), reader.id)) {
        setError(errorMessage, QStringLiteral("Вече има друг читател с номер „%1“.").arg(reader.readerNo.trimmed()));
        return false;
    }

    QSqlQuery query;
    query.prepare(QStringLiteral(
        "UPDATE readers SET reader_no = ?, first_name = ?, last_name = ?, phone = ?, email = ?,"
        " registered_on = ? WHERE id = ?"));
    bindFields(query, reader);
    query.addBindValue(reader.id);
    if (!query.exec()) {
        setError(errorMessage, QStringLiteral("Промените не са записани:\n%1").arg(query.lastError().text()));
        return false;
    }
    return true;
}

bool ReaderRepository::remove(int id, QString *errorMessage) const
{
    // БП-5: читател с история на заемания не се трие, а се анонимизира.
    QSqlQuery count;
    count.prepare(QStringLiteral("SELECT COUNT(*) FROM loans WHERE reader_id = ?"));
    count.addBindValue(id);
    if (count.exec() && count.next() && count.value(0).toInt() > 0) {
        setError(errorMessage, QStringLiteral(
                     "Читателят има %1 заемания и не може да бъде изтрит,\n"
                     "за да се запази историята на заеманията.\n\n"
                     "За да премахнете личните му данни, използвайте „Анонимизирай“.")
                     .arg(count.value(0).toInt()));
        return false;
    }

    QSqlQuery query;
    query.prepare(QStringLiteral("DELETE FROM readers WHERE id = ?"));
    query.addBindValue(id);
    if (!query.exec()) {
        setError(errorMessage, QStringLiteral("Читателят не е изтрит:\n%1").arg(query.lastError().text()));
        return false;
    }
    return true;
}

bool ReaderRepository::anonymize(int id, QString *errorMessage) const
{
    const std::optional<Reader> reader = findById(id);
    if (!reader) {
        setError(errorMessage, QStringLiteral("Читателят вече не съществува."));
        return false;
    }
    if (reader->isAnonymized()) {
        setError(errorMessage, QStringLiteral("Читателят вече е анонимизиран."));
        return false;
    }

    // БП-13: докато има книги у себе си, трябва да знаем кой е.
    const int active = activeLoanCount(id);
    if (active > 0) {
        setError(errorMessage, QStringLiteral(
                     "Читателят има %1 невърнати материала.\n"
                     "Анонимизирането е възможно след връщането им.").arg(active));
        return false;
    }

    // Личните данни се заменят; редът и заеманията остават за статистика.
    // Номерът също се сменя - иначе по картата би могло да се разбере кой е.
    QSqlQuery query;
    query.prepare(QStringLiteral(
        "UPDATE readers SET reader_no = ?, first_name = ?, last_name = ?,"
        " phone = NULL, email = NULL, anonymized_on = ? WHERE id = ?"));
    query.addBindValue(QStringLiteral("ANON-%1").arg(id));
    query.addBindValue(QStringLiteral("Анонимизиран"));
    query.addBindValue(QStringLiteral("читател"));
    query.addBindValue(dateToSql(QDate::currentDate()));
    query.addBindValue(id);
    if (!query.exec()) {
        setError(errorMessage, QStringLiteral("Читателят не е анонимизиран:\n%1").arg(query.lastError().text()));
        return false;
    }
    return true;
}

int ReaderRepository::activeLoanCount(int readerId) const
{
    QSqlQuery query;
    query.prepare(QStringLiteral("SELECT COUNT(*) FROM loans WHERE reader_id = ? AND return_date IS NULL"));
    query.addBindValue(readerId);
    return (query.exec() && query.next()) ? query.value(0).toInt() : 0;
}

bool ReaderRepository::readerNoTaken(const QString &readerNo, int exceptId) const
{
    QSqlQuery query;
    query.prepare(QStringLiteral("SELECT 1 FROM readers WHERE reader_no = ? AND id <> ?"));
    query.addBindValue(readerNo);
    query.addBindValue(exceptId);
    return query.exec() && query.next();
}
