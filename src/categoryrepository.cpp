#include "categoryrepository.h"

#include "sqlutil.h"

#include <QSqlError>
#include <QSqlQuery>

#include <algorithm>

using SqlUtil::setError;

QList<CategoryListItem> CategoryRepository::allWithCounts(QString *errorMessage) const
{
    QList<CategoryListItem> result;
    QSqlQuery query;
    // Броят се и физическите материали, и електронните издания.
    // Подзаявките дават 0 за празна категория.
    if (!query.exec(QStringLiteral(
            "SELECT c.id, c.name,"
            " (SELECT COUNT(*) FROM materials m WHERE m.category_id = c.id)"
            " + (SELECT COUNT(*) FROM e_editions e WHERE e.category_id = c.id)"
            " FROM categories c"))) {
        setError(errorMessage, query.lastError().text());
        return result;
    }
    while (query.next())
        result.append({{query.value(0).toInt(), query.value(1).toString()}, query.value(2).toInt()});

    // Подреждаме в C++, а не с ORDER BY: SQLite сравнява кирилицата по
    // байтове (всички главни букви преди малките), а localeAwareCompare
    // подрежда по азбучния ред на езика.
    std::sort(result.begin(), result.end(), [](const CategoryListItem &a, const CategoryListItem &b) {
        return QString::localeAwareCompare(a.category.name, b.category.name) < 0;
    });
    return result;
}

QList<Category> CategoryRepository::all(QString *errorMessage) const
{
    QList<Category> result;
    for (const CategoryListItem &item : allWithCounts(errorMessage))
        result.append(item.category);
    return result;
}

bool CategoryRepository::checkName(const QString &name, int exceptId, QString *errorMessage) const
{
    if (name.isEmpty()) {
        setError(errorMessage, QStringLiteral("Въведете име на категорията."));
        return false;
    }
    // UNIQUE в базата различава "Учебници" от "учебници", затова
    // сравняваме в C++, без значение от главни/малки букви.
    for (const Category &other : all()) {
        if (other.id != exceptId && other.name.compare(name, Qt::CaseInsensitive) == 0) {
            setError(errorMessage, QStringLiteral("Вече има категория „%1“.").arg(other.name));
            return false;
        }
    }
    return true;
}

bool CategoryRepository::insert(Category &category, QString *errorMessage) const
{
    // simplified() маха интервалите отпред/отзад и повторените по средата.
    const QString name = category.name.simplified();
    if (!checkName(name, 0, errorMessage))
        return false;

    QSqlQuery query;
    query.prepare(QStringLiteral("INSERT INTO categories (name) VALUES (?)"));
    query.addBindValue(name);
    if (!query.exec()) {
        setError(errorMessage, QStringLiteral("Категорията не е записана:\n%1").arg(query.lastError().text()));
        return false;
    }
    category.id = query.lastInsertId().toInt();
    category.name = name;
    return true;
}

bool CategoryRepository::update(const Category &category, QString *errorMessage) const
{
    const QString name = category.name.simplified();
    if (!checkName(name, category.id, errorMessage))
        return false;

    QSqlQuery query;
    query.prepare(QStringLiteral("UPDATE categories SET name = ? WHERE id = ?"));
    query.addBindValue(name);
    query.addBindValue(category.id);
    if (!query.exec()) {
        setError(errorMessage, QStringLiteral("Категорията не е преименувана:\n%1").arg(query.lastError().text()));
        return false;
    }
    if (query.numRowsAffected() == 0) {
        setError(errorMessage, QStringLiteral("Категорията вече не съществува."));
        return false;
    }
    return true;
}

bool CategoryRepository::remove(int id, QString *errorMessage) const
{
    // БП-15. Базата също би отказала (ON DELETE RESTRICT), но така
    // библиотекарят получава разбираемо съобщение.
    QSqlQuery count;
    count.prepare(QStringLiteral("SELECT (SELECT COUNT(*) FROM materials WHERE category_id = ?)"
                                 " + (SELECT COUNT(*) FROM e_editions WHERE category_id = ?)"));
    count.addBindValue(id);
    count.addBindValue(id);
    if (count.exec() && count.next() && count.value(0).toInt() > 0) {
        setError(errorMessage, QStringLiteral(
                     "Категорията не може да бъде изтрита: материали в нея - %1.\n"
                     "Първо сменете категорията им.").arg(count.value(0).toInt()));
        return false;
    }

    QSqlQuery query;
    query.prepare(QStringLiteral("DELETE FROM categories WHERE id = ?"));
    query.addBindValue(id);
    if (!query.exec()) {
        setError(errorMessage, QStringLiteral("Категорията не е изтрита:\n%1").arg(query.lastError().text()));
        return false;
    }
    if (query.numRowsAffected() == 0) {
        setError(errorMessage, QStringLiteral("Категорията вече не съществува."));
        return false;
    }
    return true;
}
