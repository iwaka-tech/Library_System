#pragma once

#include <QDate>
#include <QTableWidgetItem>

// Клетка с дата за таблиците в прозорците.
//
// Ако в клетката сложим просто QDate, Qt я показва във формата на
// Windows - при английски настройки "11/26/2026", което за български
// потребител е объркващо. Затова показваме текст "26.11.2026", а пазим
// и самата дата, за да се подрежда хронологично при клик върху колоната
// (като текст "10.01.2027" би излязло ПРЕДИ "26.11.2026").
class DateTableItem : public QTableWidgetItem
{
public:
    explicit DateTableItem(const QDate &date)
        : QTableWidgetItem(date.isValid() ? date.toString(QStringLiteral("dd.MM.yyyy")) : QString())
    {
        setData(DateRole, date);
    }

    // QTableWidget вика operator< при подреждане по колоната.
    // Празна (невалидна) дата е "по-малка" от всяка истинска.
    bool operator<(const QTableWidgetItem &other) const override
    {
        return data(DateRole).toDate() < other.data(DateRole).toDate();
    }

private:
    // Собствена "роля" (слот за данни) в клетката - след Qt::UserRole,
    // за да не се смесва с id-тата, които пазим в Qt::UserRole.
    static constexpr int DateRole = Qt::UserRole + 1;
};
