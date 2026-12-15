#include "eresourcerepository.h"

#include "sqlutil.h"

#include <QSqlError>
#include <QSqlQuery>
#include <QUrl>

#include <algorithm>

using SqlUtil::nullIfEmpty;
using SqlUtil::setError;

bool EResourceRepository::validate(const EResource &resource, QString *errorMessage)
{
    if (resource.name.trimmed().isEmpty()) {
        setError(errorMessage, QStringLiteral("Въведете име на ресурса."));
        return false;
    }
    // Само https: адресът се отваря с QDesktopServices::openUrl, а той
    // би стартирал и локален файл (file://) или друга програма.
    // StrictMode отказва адреси с интервали и други невалидни знаци.
    const QUrl url(resource.url.trimmed(), QUrl::StrictMode);
    if (!url.isValid() || url.scheme() != QStringLiteral("https") || url.host().isEmpty()) {
        setError(errorMessage, QStringLiteral("Адресът трябва да е пълен и да започва с https://"));
        return false;
    }
    return true;
}

QList<EResource> EResourceRepository::all(QString *errorMessage) const
{
    QList<EResource> result;
    QSqlQuery query;
    if (!query.exec(QStringLiteral("SELECT id, name, url, description FROM e_resources"))) {
        setError(errorMessage, query.lastError().text());
        return result;
    }
    while (query.next())
        result.append({query.value(0).toInt(), query.value(1).toString(),
                       query.value(2).toString(), query.value(3).toString()});
    std::sort(result.begin(), result.end(), [](const EResource &a, const EResource &b) {
        return QString::localeAwareCompare(a.name, b.name) < 0;
    });
    return result;
}

bool EResourceRepository::nameTaken(const QString &name, int exceptId) const
{
    // Сравнение в C++: SQLite не прави разлика между главни и малки
    // букви само за латиницата, а имената може да са и на кирилица.
    for (const EResource &other : all())
        if (other.id != exceptId && other.name.compare(name, Qt::CaseInsensitive) == 0)
            return true;
    return false;
}

bool EResourceRepository::insert(EResource &resource, QString *errorMessage) const
{
    if (!validate(resource, errorMessage))
        return false;
    const QString name = resource.name.simplified();
    if (nameTaken(name, 0)) {
        setError(errorMessage, QStringLiteral("Вече има ресурс „%1“.").arg(name));
        return false;
    }
    QSqlQuery query;
    query.prepare(QStringLiteral("INSERT INTO e_resources (name, url, description) VALUES (?, ?, ?)"));
    query.addBindValue(name);
    query.addBindValue(resource.url.trimmed());
    query.addBindValue(nullIfEmpty(resource.description.trimmed()));
    if (!query.exec()) {
        setError(errorMessage, QStringLiteral("Ресурсът не е записан:\n%1").arg(query.lastError().text()));
        return false;
    }
    resource.id = query.lastInsertId().toInt();
    resource.name = name;
    return true;
}

bool EResourceRepository::update(const EResource &resource, QString *errorMessage) const
{
    if (!validate(resource, errorMessage))
        return false;
    const QString name = resource.name.simplified();
    if (nameTaken(name, resource.id)) {
        setError(errorMessage, QStringLiteral("Вече има ресурс „%1“.").arg(name));
        return false;
    }
    QSqlQuery query;
    query.prepare(QStringLiteral("UPDATE e_resources SET name = ?, url = ?, description = ? WHERE id = ?"));
    query.addBindValue(name);
    query.addBindValue(resource.url.trimmed());
    query.addBindValue(nullIfEmpty(resource.description.trimmed()));
    query.addBindValue(resource.id);
    if (!query.exec()) {
        setError(errorMessage, QStringLiteral("Ресурсът не е записан:\n%1").arg(query.lastError().text()));
        return false;
    }
    if (query.numRowsAffected() == 0) {
        setError(errorMessage, QStringLiteral("Ресурсът вече не съществува."));
        return false;
    }
    return true;
}

bool EResourceRepository::remove(int id, QString *errorMessage) const
{
    QSqlQuery query;
    query.prepare(QStringLiteral("DELETE FROM e_resources WHERE id = ?"));
    query.addBindValue(id);
    if (!query.exec()) {
        setError(errorMessage, QStringLiteral("Ресурсът не е изтрит:\n%1").arg(query.lastError().text()));
        return false;
    }
    if (query.numRowsAffected() == 0) {
        setError(errorMessage, QStringLiteral("Ресурсът вече не съществува."));
        return false;
    }
    return true;
}
