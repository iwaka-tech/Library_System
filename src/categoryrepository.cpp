#include "categoryrepository.h"

#include <QSqlError>
#include <QSqlQuery>

#include <algorithm>

QList<Category> CategoryRepository::all(QString *errorMessage) const
{
    QList<Category> result;
    QSqlQuery query;
    if (!query.exec(QStringLiteral("SELECT id, name FROM categories"))) {
        if (errorMessage)
            *errorMessage = query.lastError().text();
        return result;
    }
    while (query.next())
        result.append({query.value(0).toInt(), query.value(1).toString()});

    // Подреждаме в C++, а не с ORDER BY: SQLite сравнява кирилицата по
    // байтове (всички главни букви преди малките), а localeAwareCompare
    // подрежда по азбучния ред на езика.
    std::sort(result.begin(), result.end(), [](const Category &a, const Category &b) {
        return QString::localeAwareCompare(a.name, b.name) < 0;
    });
    return result;
}
