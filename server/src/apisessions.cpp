#include "apisessions.h"

#include "secretkey.h"

#include <QDateTime>
#include <QSqlError>
#include <QSqlQuery>

namespace {
QString nowText(qint64 addSecs = 0)
{
    return QDateTime::currentDateTime().addSecs(addSecs).toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
}
} // namespace

QString ApiSessions::hash(const QString &token)
{
    return SecretKey::hash(token);
}

QString ApiSessions::create(const ApiUser &user, int validDays, QString *errorMessage) const
{
    const QString token = SecretKey::create();

    // Изтеклите сесии не трябват на никого - чистим ги при всеки вход.
    QSqlQuery cleanup;
    cleanup.prepare(QStringLiteral("DELETE FROM api_sessions WHERE expires_at <= ?"));
    cleanup.addBindValue(nowText());
    cleanup.exec();

    QSqlQuery q;
    q.prepare(QStringLiteral("INSERT INTO api_sessions (token_hash, email, name, role, expires_at) VALUES (?, ?, ?, ?, ?)"));
    q.addBindValue(hash(token));
    q.addBindValue(user.email);
    q.addBindValue(user.name);
    q.addBindValue(user.role);
    q.addBindValue(nowText(qint64(validDays) * 24 * 3600));
    if (!q.exec()) {
        if (errorMessage)
            *errorMessage = q.lastError().text();
        return {};
    }
    return token;
}

std::optional<ApiUser> ApiSessions::find(const QString &token) const
{
    if (token.isEmpty() || token.size() > 100)
        return std::nullopt;
    QSqlQuery q;
    q.prepare(QStringLiteral("SELECT email, name, role FROM api_sessions WHERE token_hash = ? AND expires_at > ?"));
    q.addBindValue(hash(token));
    q.addBindValue(nowText());
    if (!q.exec() || !q.next())
        return std::nullopt;
    return ApiUser{q.value(0).toString(), q.value(1).toString(), q.value(2).toString()};
}

void ApiSessions::remove(const QString &token) const
{
    QSqlQuery q;
    q.prepare(QStringLiteral("DELETE FROM api_sessions WHERE token_hash = ?"));
    q.addBindValue(hash(token));
    q.exec();
}
