#include "accessrepository.h"

#include "sqlutil.h"

#include <QRegularExpression>
#include <QSqlError>
#include <QSqlQuery>

using SqlUtil::setError;

bool AccessRepository::isDomainEmail(const QString &email, const QString &domain)
{
    // Локалната част: букви, цифри и . _ % + - ; след @ - точно домейнът.
    // QRegularExpression::escape - точката в "trakia-uni.bg" да е буквална.
    const QRegularExpression pattern(
        QStringLiteral("^[A-Za-z0-9._%+-]+@%1$").arg(QRegularExpression::escape(domain)),
        QRegularExpression::CaseInsensitiveOption);
    return !domain.isEmpty() && pattern.match(email.trimmed()).hasMatch();
}

QStringList AccessRepository::librarians(QString *errorMessage) const
{
    QStringList result;
    QSqlQuery query;
    if (!query.exec(QStringLiteral("SELECT email FROM librarians ORDER BY email"))) {
        setError(errorMessage, query.lastError().text());
        return result;
    }
    while (query.next())
        result << query.value(0).toString();
    return result;
}

bool AccessRepository::isLibrarian(const QString &email) const
{
    // Колоната е COLLATE NOCASE, затова "=" не прави разлика между
    // главни и малки букви (имейлите са на латиница - там NOCASE работи).
    QSqlQuery query;
    query.prepare(QStringLiteral("SELECT 1 FROM librarians WHERE email = ?"));
    query.addBindValue(email.trimmed());
    return query.exec() && query.next();
}

bool AccessRepository::addLibrarian(const QString &email, const QString &domain, QString *errorMessage) const
{
    const QString clean = email.trimmed().toLower();
    if (!isDomainEmail(clean, domain)) {
        setError(errorMessage, QStringLiteral("Въведете университетски имейл (име@%1).").arg(domain));
        return false;
    }
    if (isLibrarian(clean)) {
        setError(errorMessage, QStringLiteral("%1 вече е библиотекар.").arg(clean));
        return false;
    }
    QSqlQuery query;
    query.prepare(QStringLiteral("INSERT INTO librarians (email) VALUES (?)"));
    query.addBindValue(clean);
    if (!query.exec()) {
        setError(errorMessage, QStringLiteral("Библиотекарят не е добавен:\n%1").arg(query.lastError().text()));
        return false;
    }
    return true;
}

bool AccessRepository::removeLibrarian(const QString &email, const QString &currentEmail,
                                       QString *errorMessage) const
{
    if (email.compare(currentEmail, Qt::CaseInsensitive) == 0) {
        setError(errorMessage, QStringLiteral("Не можете да премахнете собствения си достъп."));
        return false;
    }
    QSqlQuery query;
    query.prepare(QStringLiteral("DELETE FROM librarians WHERE email = ?"));
    query.addBindValue(email);
    if (!query.exec()) {
        setError(errorMessage, query.lastError().text());
        return false;
    }
    if (query.numRowsAffected() == 0) {
        setError(errorMessage, QStringLiteral("%1 не е библиотекар.").arg(email));
        return false;
    }
    return true;
}

int AccessRepository::readerIdForEmail(const QString &email) const
{
    // lower() в SQLite работи само за латиница - тук е достатъчно,
    // защото имейлите са на латиница.
    QSqlQuery query;
    query.prepare(QStringLiteral(
        "SELECT id FROM readers WHERE lower(email) = lower(?) AND anonymized_on IS NULL"
        " ORDER BY id LIMIT 1"));
    query.addBindValue(email.trimmed());
    return query.exec() && query.next() ? query.value(0).toInt() : 0;
}

std::optional<UserSession> AccessRepository::sessionFor(const QString &email, const QString &name,
                                                        QString *errorMessage) const
{
    UserSession session;
    session.email = email.trimmed().toLower();
    session.name = name;
    session.readerId = readerIdForEmail(session.email);

    QSqlQuery count;
    if (!count.exec(QStringLiteral("SELECT COUNT(*) FROM librarians")) || !count.next()) {
        setError(errorMessage, count.lastError().text());
        return std::nullopt;
    }
    if (count.value(0).toInt() == 0) {
        QSqlQuery insert;
        insert.prepare(QStringLiteral("INSERT INTO librarians (email) VALUES (?)"));
        insert.addBindValue(session.email);
        if (!insert.exec()) {
            setError(errorMessage, insert.lastError().text());
            return std::nullopt;
        }
        session.firstLibrarian = true;
    }
    session.role = isLibrarian(session.email) ? UserRole::Librarian : UserRole::Reader;
    return session;
}
