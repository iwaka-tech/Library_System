#pragma once

// Отметки (bookmarks) на студента в едно издание (таблица bookmarks).
// Мястото е текст, както при reading_progress: "12" = страница 12 при PDF.
// Затова същата таблица ще работи и за EPUB, където няма страници.

#include <QList>
#include <QString>

#include <optional>

struct Bookmark
{
    QString position;
    QString note;      // по желание: защо си е отбелязал мястото
    QString createdAt; // гггг-ММ-дд чч:мм:сс
};

class BookmarkRepository
{
public:
    static constexpr int MaxNoteLength = 300;
    static constexpr int MaxPerEdition = 500; // пази базата от безкрайно пълнене

    // Отметките в реда, в който са в книгата. nullopt = грешка.
    std::optional<QList<Bookmark>> all(const QString &studentEmail, int editionId, QString *errorMessage) const;
    // Добавя отметка; ако на това място вече има - сменя само бележката.
    bool save(const QString &studentEmail, int editionId, const QString &position, const QString &note,
              QString *errorMessage) const;
    // Маха отметка. Ако я няма, също е успех - целта е изпълнена.
    bool remove(const QString &studentEmail, int editionId, const QString &position, QString *errorMessage) const;
};
