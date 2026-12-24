#pragma once

// Бележки на студента към едно издание (таблици notes и note_quotes).
//
// Една бележка = текст + цитати от книгата. В текста цитатът се посочва с
// номер в скоби - "[1]" - както в научна статия, а самият цитат (какво
// пише, на коя страница) е отделен ред в note_quotes. Затова приложението
// може да върне студента на точното място и да го оцвети.

#include <QList>
#include <QString>

#include <optional>

struct NoteQuote
{
    int number = 0;   // номерът в текста на бележката: [1], [2]...
    QString position; // страница (като текст, както при отметките)
    int start = 0;    // къде в страницата започва - ако текстът се среща два пъти
    QString text;     // самият цитат
};

struct Note
{
    int id = 0;
    QString body;
    QString createdAt;
    QString updatedAt;
    QList<NoteQuote> quotes;
};

class NoteRepository
{
public:
    static constexpr int MaxBodyLength = 20000;
    static constexpr int MaxQuoteLength = 2000;
    static constexpr int MaxQuotesPerNote = 100;
    static constexpr int MaxPerEdition = 500;

    // Бележките към изданието, най-старата първа. nullopt = грешка.
    std::optional<QList<Note>> all(const QString &studentEmail, int editionId, QString *errorMessage) const;
    std::optional<Note> find(const QString &studentEmail, int noteId) const;
    // Нова бележка; note.id получава номера ѝ.
    bool insert(const QString &studentEmail, int editionId, Note &note, QString *errorMessage) const;
    // Заменя цялата бележка (текст и цитати). false и празна грешка = няма такава.
    bool update(const QString &studentEmail, const Note &note, QString *errorMessage) const;
    bool remove(const QString &studentEmail, int noteId, QString *errorMessage) const;
};
