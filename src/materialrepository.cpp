#include "materialrepository.h"

#include "isbn.h"
#include "sqlutil.h"

#include <QDate>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

#include <algorithm>

using SqlUtil::nullIfEmpty;
using SqlUtil::nullIfZero;
using SqlUtil::setError;

namespace {

// Условие "материалът m е зает в момента" - използва се в SELECT и WHERE.
// Това е постоянен текст в кода, НЕ въведен от потребителя, затова е
// безопасно да се слепи в заявката. Въведените от потребителя стойности
// винаги се подават през addBindValue() (защита от SQL injection).
const QString kIsBorrowed = QStringLiteral(
    "EXISTS (SELECT 1 FROM loans l WHERE l.material_id = m.id AND l.return_date IS NULL)");

const QString kSelectColumns = QStringLiteral(
    "SELECT m.id, m.inventory_no, m.type, m.title, m.author, m.category_id, m.year, m.location,"
    " m.isbn, m.status");

Material readMaterial(const QSqlQuery &query)
{
    Material m;
    m.id = query.value(QStringLiteral("id")).toInt();
    m.inventoryNo = query.value(QStringLiteral("inventory_no")).toString();
    m.type = query.value(QStringLiteral("type")).toString();
    m.title = query.value(QStringLiteral("title")).toString();
    m.author = query.value(QStringLiteral("author")).toString();         // NULL -> ""
    m.categoryId = query.value(QStringLiteral("category_id")).toInt();   // NULL -> 0
    m.year = query.value(QStringLiteral("year")).toInt();                // NULL -> 0
    m.location = query.value(QStringLiteral("location")).toString();
    m.isbn = query.value(QStringLiteral("isbn")).toString();
    m.status = query.value(QStringLiteral("status")).toString();
    return m;
}

// Подава полетата в реда на колоните в INSERT/UPDATE заявките по-долу.
// status НЕ е тук: при нов материал базата слага 'active' (DEFAULT), а
// промяната става само през setStatus() - с проверка дали не е зает.
void bindFields(QSqlQuery &query, const Material &m)
{
    query.addBindValue(m.inventoryNo.trimmed());
    query.addBindValue(m.type);
    query.addBindValue(m.title.trimmed());
    query.addBindValue(nullIfEmpty(m.author));
    query.addBindValue(nullIfZero(m.categoryId));
    query.addBindValue(nullIfZero(m.year));
    query.addBindValue(nullIfEmpty(m.location));
    query.addBindValue(nullIfEmpty(Isbn::normalize(m.isbn))); // пази се без тирета
}

} // namespace

// Проверка на данните ПРЕДИ запис (БП-7, БП-12).
//
// Проверките са подредени като полетата във формата. При първата
// открита грешка връщаме false със съобщение за библиотекаря -
// той поправя едно поле наведнъж, а прозорецът остава отворен.
//
// Защо проверяваме тук, след като базата има NOT NULL и CHECK?
//   - Базата отговаря с технически текст ("CHECK constraint failed: ..."),
//     а тук даваме разбираемо съобщение на български.
//   - Някои правила базата не може да провери: годината спрямо текущата
//     дата (CHECK не може да ползва днешната дата) и контролната цифра
//     на ISBN.
// Ограниченията в базата остават като последна защита, ако някой ден
// данни се запишат, без да минат оттук.
bool MaterialRepository::validate(const Material &material, QString *errorMessage)
{
    // 1. Инвентарен номер - задължителен. trimmed() маха интервалите
    //    в двата края, така че "   " се смята за празно.
    if (material.inventoryNo.trimmed().isEmpty()) {
        setError(errorMessage, QStringLiteral("Въведете инвентарен номер."));
        return false;
    }

    // 2. Вид - само от допустимите кодове ("book", "magazine", "other").
    //    От менюто не може да дойде друго, но методът е публичен и може
    //    да бъде извикан и от друго място (напр. импорт от файл).
    if (!MaterialType::allCodes().contains(material.type)) {
        setError(errorMessage, QStringLiteral("Изберете вид на материала."));
        return false;
    }

    // 3. Заглавие - задължително.
    if (material.title.trimmed().isEmpty()) {
        setError(errorMessage, QStringLiteral("Въведете заглавие."));
        return false;
    }

    // 4. Година - 0 означава "неизвестна" и е позволено. Иначе: не преди
    //    печатната преса (~1450) и не в бъдещето.
    const int currentYear = QDate::currentDate().year();
    if (material.year != 0 && (material.year < 1450 || material.year > currentYear)) {
        setError(errorMessage, QStringLiteral("Годината трябва да е между 1450 и %1.").arg(currentYear));
        return false;
    }

    // 5. ISBN/ISSN - не е задължителен, но ако е попълнен, трябва да е
    //    валиден. Isbn::isValid() сам маха тиретата и проверява
    //    контролната цифра.
    if (!material.isbn.trimmed().isEmpty() && !Isbn::isValid(material.isbn)) {
        setError(errorMessage, QStringLiteral(
                     "ISBN/ISSN „%1“ не е валиден.\n"
                     "ISBN има 10 или 13 знака, ISSN - 8. Проверете цифрите:\n"
                     "последната (контролна) цифра не съответства на останалите.")
                     .arg(material.isbn.trimmed()));
        return false;
    }

    return true;
}

QList<MaterialListItem> MaterialRepository::search(const MaterialFilter &filter, QString *errorMessage) const
{
    // Сглобяваме WHERE само от условията, които са зададени.
    QStringList conditions;
    QVariantList values;
    if (filter.categoryId > 0) {
        conditions << QStringLiteral("m.category_id = ?");
        values << filter.categoryId;
    }
    switch (filter.status) {
    case MaterialFilter::Status::Any:
        break;
    case MaterialFilter::Status::Available: // в наличност И не е заемен
        conditions << QStringLiteral("m.status = ?") << QStringLiteral("NOT ") + kIsBorrowed;
        values << MaterialStatus::Active;
        break;
    case MaterialFilter::Status::Borrowed:
        conditions << kIsBorrowed;
        break;
    case MaterialFilter::Status::WrittenOff:
        conditions << QStringLiteral("m.status <> ?");
        values << MaterialStatus::Active;
        break;
    }

    QString sql = kSelectColumns
                  + QStringLiteral(", c.name AS category_name, ") + kIsBorrowed + QStringLiteral(" AS is_borrowed"
                  " FROM materials m"
                  " LEFT JOIN categories c ON c.id = m.category_id");
    if (!conditions.isEmpty())
        sql += QStringLiteral(" WHERE ") + conditions.join(QStringLiteral(" AND "));

    QSqlQuery query;
    query.prepare(sql);
    for (const QVariant &value : values)
        query.addBindValue(value);

    QList<MaterialListItem> result;
    if (!query.exec()) {
        setError(errorMessage, query.lastError().text());
        return result;
    }

    // Търсенето по текст е в C++, а не с LIKE в SQL: в SQLite LIKE и lower()
    // не различават главни/малки букви само за латиница: 'Abc' LIKE 'abc'
    // е вярно, но 'Под' LIKE 'под' - не (проверено). QString::contains с
    // Qt::CaseInsensitive работи правилно за всички езици.
    const QString text = filter.text.trimmed();
    // ISBN се пази без тирета, затова и търсеният текст се нормализира -
    // "978-954" намира "9789541234567". Така работи и сканиране с баркод четец.
    const QString isbnText = Isbn::normalize(text);
    while (query.next()) {
        MaterialListItem item;
        item.material = readMaterial(query);
        item.categoryName = query.value(QStringLiteral("category_name")).toString();
        item.borrowed = query.value(QStringLiteral("is_borrowed")).toBool();

        const Material &m = item.material;
        const bool matches = text.isEmpty()
                             || m.title.contains(text, Qt::CaseInsensitive)
                             || m.author.contains(text, Qt::CaseInsensitive)
                             || m.inventoryNo.contains(text, Qt::CaseInsensitive)
                             || (!isbnText.isEmpty() && m.isbn.contains(isbnText));
        if (matches)
            result.append(item);
    }

    std::sort(result.begin(), result.end(), [](const MaterialListItem &a, const MaterialListItem &b) {
        return QString::localeAwareCompare(a.material.title, b.material.title) < 0;
    });
    return result;
}

std::optional<Material> MaterialRepository::findById(int id) const
{
    QSqlQuery query;
    query.prepare(kSelectColumns + QStringLiteral(" FROM materials m WHERE m.id = ?"));
    query.addBindValue(id);
    if (query.exec() && query.next())
        return readMaterial(query);
    return std::nullopt;
}

std::optional<Material> MaterialRepository::findByInventoryNo(const QString &inventoryNo) const
{
    QSqlQuery query;
    query.prepare(kSelectColumns + QStringLiteral(" FROM materials m WHERE m.inventory_no = ?"));
    query.addBindValue(inventoryNo.trimmed());
    if (query.exec() && query.next())
        return readMaterial(query);
    return std::nullopt;
}

bool MaterialRepository::insert(Material &material, QString *errorMessage) const
{
    if (!validate(material, errorMessage))
        return false;

    // Проверяваме сами, за да дадем ясно съобщение. UNIQUE в базата
    // остава като последна защита.
    if (inventoryNoTaken(material.inventoryNo.trimmed(), 0)) {
        setError(errorMessage, QStringLiteral("Вече има материал с инвентарен номер „%1“.")
                                   .arg(material.inventoryNo.trimmed()));
        return false;
    }

    QSqlQuery query;
    query.prepare(QStringLiteral(
        "INSERT INTO materials (inventory_no, type, title, author, category_id, year, location, isbn)"
        " VALUES (?, ?, ?, ?, ?, ?, ?, ?)"));
    bindFields(query, material);
    if (!query.exec()) {
        setError(errorMessage, QStringLiteral("Материалът не е записан:\n%1").arg(query.lastError().text()));
        return false;
    }
    material.id = query.lastInsertId().toInt();
    material.status = MaterialStatus::Active; // стойността по подразбиране в базата
    return true;
}

bool MaterialRepository::update(const Material &material, QString *errorMessage) const
{
    if (!validate(material, errorMessage))
        return false;

    if (inventoryNoTaken(material.inventoryNo.trimmed(), material.id)) {
        setError(errorMessage, QStringLiteral("Вече има друг материал с инвентарен номер „%1“.")
                                   .arg(material.inventoryNo.trimmed()));
        return false;
    }

    QSqlQuery query;
    query.prepare(QStringLiteral(
        "UPDATE materials SET inventory_no = ?, type = ?, title = ?, author = ?,"
        " category_id = ?, year = ?, location = ?, isbn = ? WHERE id = ?"));
    bindFields(query, material);
    query.addBindValue(material.id);
    if (!query.exec()) {
        setError(errorMessage, QStringLiteral("Промените не са записани:\n%1").arg(query.lastError().text()));
        return false;
    }
    if (query.numRowsAffected() == 0) {
        setError(errorMessage, QStringLiteral("Материалът вече не съществува."));
        return false;
    }
    return true;
}

bool MaterialRepository::remove(int id, QString *errorMessage) const
{
    // БП-5: материал с история на заемания не се трие. Проверяваме сами
    // за ясно съобщение; ON DELETE RESTRICT в базата е последната защита.
    QSqlQuery count;
    count.prepare(QStringLiteral("SELECT COUNT(*) FROM loans WHERE material_id = ?"));
    count.addBindValue(id);
    if (count.exec() && count.next() && count.value(0).toInt() > 0) {
        setError(errorMessage, QStringLiteral(
                     "Материалът участва в %1 заемания и не може да бъде изтрит,\n"
                     "за да се запази историята на заеманията.\n\n"
                     "Ако е изгубен или бракуван, използвайте „Отпиши“.").arg(count.value(0).toInt()));
        return false;
    }

    QSqlQuery query;
    query.prepare(QStringLiteral("DELETE FROM materials WHERE id = ?"));
    query.addBindValue(id);
    if (!query.exec()) {
        setError(errorMessage, QStringLiteral("Материалът не е изтрит:\n%1").arg(query.lastError().text()));
        return false;
    }
    return true;
}

bool MaterialRepository::setStatus(int id, const QString &status, QString *errorMessage) const
{
    if (!MaterialStatus::allCodes().contains(status)) {
        setError(errorMessage, QStringLiteral("Непознат статус „%1“.").arg(status));
        return false;
    }

    // БП-8: книгата е у читател - първо трябва да бъде върната (или, ако е
    // изгубена от читателя, връщането се отбелязва и после се отписва).
    if (status != MaterialStatus::Active && isBorrowed(id)) {
        setError(errorMessage, QStringLiteral(
                     "Материалът е зает и не може да бъде отписан.\n"
                     "Първо отбележете връщането му."));
        return false;
    }

    QSqlQuery query;
    query.prepare(QStringLiteral("UPDATE materials SET status = ? WHERE id = ?"));
    query.addBindValue(status);
    query.addBindValue(id);
    if (!query.exec()) {
        setError(errorMessage, QStringLiteral("Статусът не е променен:\n%1").arg(query.lastError().text()));
        return false;
    }
    if (query.numRowsAffected() == 0) {
        setError(errorMessage, QStringLiteral("Материалът вече не съществува."));
        return false;
    }
    return true;
}

bool MaterialRepository::isBorrowed(int id) const
{
    QSqlQuery query;
    query.prepare(QStringLiteral("SELECT 1 FROM loans WHERE material_id = ? AND return_date IS NULL"));
    query.addBindValue(id);
    return query.exec() && query.next();
}

bool MaterialRepository::inventoryNoTaken(const QString &inventoryNo, int exceptId) const
{
    QSqlQuery query;
    query.prepare(QStringLiteral("SELECT 1 FROM materials WHERE inventory_no = ? AND id <> ?"));
    query.addBindValue(inventoryNo);
    query.addBindValue(exceptId);
    return query.exec() && query.next();
}
