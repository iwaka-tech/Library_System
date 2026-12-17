#pragma once

// Статистика за четенето на електронните издания (таблица reading_sessions):
// кои издания и категории се четат и кога. Данните ще идват от
// студентското приложение - то вика recordSession при всяко четене.

#include <QDate>
#include <QDateTime>
#include <QList>
#include <QMap>
#include <QString>

#include <optional>

// Кои сесии да се броят.
struct StatsFilter
{
    QDate from;            // включително; невалидна = без начало
    QDate to;              // включително; невалидна = без край
    // Условия по профила: field id -> стойност. Броят се само студентите,
    // които отговарят на ВСИЧКИ условия (напр. Курс = 2 И Форма = Редовна).
    // Празно = всички студенти.
    QMap<int, QString> profile;
};

struct StatsSummary
{
    int sessions = 0;  // колко пъти е отваряно издание
    int students = 0;  // различни студенти
    int editions = 0;  // различни издания
    int minutes = 0;   // общо време за четене
};

// Ред от класация: издание или категория.
struct StatsRow
{
    int id = 0;          // id на изданието/категорията (0 = без категория)
    QString name;        // заглавие или име на категория
    QString author;      // само за издания
    QString category;    // само за издания
    int sessions = 0;
    int students = 0;
    int minutes = 0;
};

class ReadingStats
{
public:
    // Записва една сесия четене. Студентът и изданието трябва да съществуват;
    // minutes е от 0 до 1440 (едно денонощие); началото не е в бъдещето.
    bool recordSession(const QString &studentEmail, int editionId, const QDateTime &startedAt, int minutes,
                       QString *errorMessage) const;

    std::optional<StatsSummary> summary(const StatsFilter &filter, QString *errorMessage = nullptr) const;
    // Най-четените издания: по брой сесии, после по време.
    QList<StatsRow> topEditions(const StatsFilter &filter, int limit, QString *errorMessage = nullptr) const;
    QList<StatsRow> categories(const StatsFilter &filter, QString *errorMessage = nullptr) const;
    // Брой сесии по дни от седмицата: [0] = понеделник ... [6] = неделя.
    QList<int> byWeekday(const StatsFilter &filter, QString *errorMessage = nullptr) const;
    // Брой сесии по час на започване: [0] = 00:00-00:59 ... [23].
    QList<int> byHour(const StatsFilter &filter, QString *errorMessage = nullptr) const;

    // "3 ч 05 мин", "45 мин"
    static QString formatMinutes(int minutes);
};
