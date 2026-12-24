#pragma once

// Статистика за четенето на електронните издания (таблица reading_sessions):
// кои заглавия, автори и категории се четат и кога - но НЕ и от кого.
// Данните идват от студентското приложение - то вика recordSession при
// всяко четене.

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
    // Група студенти: field id -> стойност. Броят се само четенията, които
    // отговарят на ВСИЧКИ условия (напр. Курс = 2 И Форма = Редовна).
    // Празно = всички студенти.
    QMap<int, QString> profile;
};

struct StatsSummary
{
    int sessions = 0;  // колко пъти е отваряно издание
    int editions = 0;  // различни издания
    int minutes = 0;   // общо време за четене
};

// Ред от класация: издание, автор или категория.
struct StatsRow
{
    int id = 0;          // id на изданието/категорията (0 = автор или без категория)
    QString name;        // заглавие, автор или име на категория
    QString author;      // само за издания
    QString category;    // само за издания
    int sessions = 0;
    int minutes = 0;
};

class ReadingStats
{
public:
    // За по-малка група статистика не се показва: ако в "4 курс, задочно" има
    // само един студент, класацията би казала точно какво чете той.
    static constexpr int MinGroupSize = 5;
    // Избрана е група и в нея има под MinGroupSize студенти. Тогава и
    // всички справки по-долу са празни.
    bool groupTooSmall(const StatsFilter &filter) const;

    // Записва една сесия четене. Студентът и изданието трябва да съществуват;
    // minutes е от 0 до 1440 (едно денонощие); началото не е в бъдещето.
    // Имейлът служи само да се препише групата на студента (факултет,
    // курс...) - в сесията той НЕ се записва.
    // clientId (по избор) - номер от устройството; повторно изпратена сесия
    // със същия номер не се записва втори път (*duplicate = true).
    bool recordSession(const QString &studentEmail, int editionId, const QDateTime &startedAt, int minutes,
                       QString *errorMessage, const QString &clientId = {}, bool *duplicate = nullptr) const;

    // Докъде е стигнал студентът (напр. "12" = страница 12 или EPUB CFI).
    bool saveProgress(const QString &studentEmail, int editionId, const QString &position,
                      QString *errorMessage) const;
    QString progress(const QString &studentEmail, int editionId) const; // празно = не е започвал

    std::optional<StatsSummary> summary(const StatsFilter &filter, QString *errorMessage = nullptr) const;
    // Най-четените издания: по брой сесии, после по време.
    QList<StatsRow> topEditions(const StatsFilter &filter, int limit, QString *errorMessage = nullptr) const;
    QList<StatsRow> authors(const StatsFilter &filter, int limit, QString *errorMessage = nullptr) const;
    QList<StatsRow> categories(const StatsFilter &filter, QString *errorMessage = nullptr) const;
    // Брой сесии по дни от седмицата: [0] = понеделник ... [6] = неделя.
    QList<int> byWeekday(const StatsFilter &filter, QString *errorMessage = nullptr) const;
    // Брой сесии по час на започване: [0] = 00:00-00:59 ... [23].
    QList<int> byHour(const StatsFilter &filter, QString *errorMessage = nullptr) const;

    // "3 ч 05 мин", "45 мин"
    static QString formatMinutes(int minutes);
};
