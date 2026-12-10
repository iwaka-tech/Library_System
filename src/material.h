#pragma once

#include <QString>
#include <QStringList>

// Един библиотечен материал (ред от таблицата materials).
// Обикновена структура с данни - без логика и без SQL. Така може да се
// подава между слоевете (база -> логика -> прозорци), без те да зависят
// един от друг.
struct Material
{
    int id = 0;          // 0 = още не е записан в базата
    QString inventoryNo;
    QString type;        // код: "book", "magazine" или "other"
    QString title;
    QString author;      // празен = без автор (в базата NULL)
    int categoryId = 0;  // 0 = без категория (в базата NULL)
    int year = 0;        // 0 = неизвестна година (в базата NULL)
    QString location;
    QString isbn;        // ISBN/ISSN без тирета; празен = няма (в базата NULL)
    QString status = QStringLiteral("active"); // вж. MaterialStatus по-долу
};

// Една и съща информация за видовете материали се използва на няколко
// места (падащо меню, таблица, проверки) - затова е на едно място тук.
namespace MaterialType {

inline const QString Book = QStringLiteral("book");
inline const QString Magazine = QStringLiteral("magazine");
inline const QString Other = QStringLiteral("other");

// Всички допустими кодове, в реда, в който се показват в менюто.
QStringList allCodes();

// Текст за екрана: "book" -> "Книга". За непознат код връща самия код.
QString displayName(const QString &code);

} // namespace MaterialType

// Физическо състояние на екземпляра (колона materials.status).
// "Зает" НЕ е тук - заетостта се изчислява от таблицата loans.
namespace MaterialStatus {

inline const QString Active = QStringLiteral("active");          // в наличност
inline const QString Lost = QStringLiteral("lost");              // изгубен
inline const QString WrittenOff = QStringLiteral("written_off"); // бракуван

QStringList allCodes();
QString displayName(const QString &code); // "lost" -> "Изгубен"

} // namespace MaterialStatus
