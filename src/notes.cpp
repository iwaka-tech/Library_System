#include "notes.h"

#include <QHash>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

namespace {

bool fail(QString *errorMessage, const QString &text)
{
    if (errorMessage)
        *errorMessage = text;
    return false;
}

QString normalized(const QString &email)
{
    return email.trimmed().toLower();
}

bool validate(const Note &note, QString *errorMessage)
{
    if (note.body.trimmed().isEmpty() && note.quotes.isEmpty())
        return fail(errorMessage, QStringLiteral("Бележката е празна."));
    if (note.body.size() > NoteRepository::MaxBodyLength)
        return fail(errorMessage, QStringLiteral("Бележката е до %1 знака.").arg(NoteRepository::MaxBodyLength));
    if (note.quotes.size() > NoteRepository::MaxQuotesPerNote)
        return fail(errorMessage, QStringLiteral("Най-много %1 цитата в една бележка.").arg(NoteRepository::MaxQuotesPerNote));
    QSet<int> numbers;
    for (const NoteQuote &q : note.quotes) {
        if (q.number < 1 || numbers.contains(q.number))
            return fail(errorMessage, QStringLiteral("Невалиден номер на цитат."));
        numbers.insert(q.number);
        if (q.position.trimmed().isEmpty() || q.position.size() > 200 || q.start < 0)
            return fail(errorMessage, QStringLiteral("Невалидно място на цитат."));
        if (q.text.trimmed().isEmpty() || q.text.size() > NoteRepository::MaxQuoteLength)
            return fail(errorMessage, QStringLiteral("Цитатът е от 1 до %1 знака.").arg(NoteRepository::MaxQuoteLength));
    }
    return true;
}

bool insertQuotes(int noteId, const QList<NoteQuote> &quotes, QString *errorMessage)
{
    QSqlQuery q;
    q.prepare(QStringLiteral("INSERT INTO note_quotes (note_id, number, position, start_offset, quote)"
                             " VALUES (?, ?, ?, ?, ?)"));
    for (const NoteQuote &quote : quotes) {
        q.addBindValue(noteId);
        q.addBindValue(quote.number);
        q.addBindValue(quote.position.trimmed());
        q.addBindValue(quote.start);
        q.addBindValue(quote.text.trimmed());
        if (!q.exec())
            return fail(errorMessage, QStringLiteral("Цитатът не е записан: %1").arg(q.lastError().text()));
    }
    return true;
}

// Бележката и цитатите ѝ се записват заедно или изобщо не се записват -
// иначе текстът би сочил към [3], а такъв цитат да няма.
template <typename Work>
bool inTransaction(QString *errorMessage, Work work)
{
    QSqlDatabase db = QSqlDatabase::database();
    if (!db.transaction())
        return fail(errorMessage, QStringLiteral("Бележката не е записана: %1").arg(db.lastError().text()));
    if (!work()) {
        db.rollback();
        return false;
    }
    if (!db.commit()) {
        const QString error = db.lastError().text();
        db.rollback();
        return fail(errorMessage, QStringLiteral("Бележката не е записана: %1").arg(error));
    }
    return true;
}

} // namespace

std::optional<QList<Note>> NoteRepository::all(const QString &studentEmail, int editionId, QString *errorMessage) const
{
    QList<Note> notes;
    QHash<int, qsizetype> index; // id на бележка -> мястото ѝ в списъка
    QSqlQuery q;
    q.prepare(QStringLiteral("SELECT id, body, created_at, updated_at FROM notes"
                             " WHERE student_email = ? AND edition_id = ? ORDER BY id"));
    q.addBindValue(normalized(studentEmail));
    q.addBindValue(editionId);
    if (!q.exec()) {
        fail(errorMessage, QStringLiteral("Бележките не могат да бъдат прочетени: %1").arg(q.lastError().text()));
        return std::nullopt;
    }
    while (q.next()) {
        index.insert(q.value(0).toInt(), notes.size());
        notes.append({q.value(0).toInt(), q.value(1).toString(), q.value(2).toString(), q.value(3).toString(), {}});
    }

    // Всички цитати наведнъж: две заявки общо, а не по една за всяка
    // бележка (проблемът "N+1 заявки").
    q.prepare(QStringLiteral("SELECT nq.note_id, nq.number, nq.position, nq.start_offset, nq.quote"
                             " FROM note_quotes nq JOIN notes n ON n.id = nq.note_id"
                             " WHERE n.student_email = ? AND n.edition_id = ? ORDER BY nq.note_id, nq.number"));
    q.addBindValue(normalized(studentEmail));
    q.addBindValue(editionId);
    if (!q.exec()) {
        fail(errorMessage, QStringLiteral("Цитатите не могат да бъдат прочетени: %1").arg(q.lastError().text()));
        return std::nullopt;
    }
    while (q.next()) {
        const auto it = index.constFind(q.value(0).toInt());
        if (it != index.constEnd())
            notes[*it].quotes.append({q.value(1).toInt(), q.value(2).toString(), q.value(3).toInt(), q.value(4).toString()});
    }
    return notes;
}

std::optional<Note> NoteRepository::find(const QString &studentEmail, int noteId) const
{
    QSqlQuery q;
    q.prepare(QStringLiteral("SELECT edition_id FROM notes WHERE id = ? AND student_email = ?"));
    q.addBindValue(noteId);
    q.addBindValue(normalized(studentEmail));
    if (!q.exec() || !q.next())
        return std::nullopt;
    const auto notes = all(studentEmail, q.value(0).toInt(), nullptr);
    if (notes)
        for (const Note &n : *notes)
            if (n.id == noteId)
                return n;
    return std::nullopt;
}

bool NoteRepository::insert(const QString &studentEmail, int editionId, Note &note, QString *errorMessage) const
{
    if (!validate(note, errorMessage))
        return false;
    QSqlQuery count;
    count.prepare(QStringLiteral("SELECT COUNT(*) FROM notes WHERE student_email = ? AND edition_id = ?"));
    count.addBindValue(normalized(studentEmail));
    count.addBindValue(editionId);
    if (count.exec() && count.next() && count.value(0).toInt() >= MaxPerEdition)
        return fail(errorMessage, QStringLiteral("Най-много %1 бележки към едно издание.").arg(MaxPerEdition));
    count.finish(); // отворена заявка за четене пречи на транзакцията

    return inTransaction(errorMessage, [&] {
        QSqlQuery q;
        q.prepare(QStringLiteral("INSERT INTO notes (student_email, edition_id, body) VALUES (?, ?, ?)"));
        q.addBindValue(normalized(studentEmail));
        q.addBindValue(editionId);
        q.addBindValue(note.body);
        if (!q.exec())
            return fail(errorMessage, QStringLiteral("Бележката не е записана: %1").arg(q.lastError().text()));
        note.id = q.lastInsertId().toInt();
        return insertQuotes(note.id, note.quotes, errorMessage);
    });
}

bool NoteRepository::update(const QString &studentEmail, const Note &note, QString *errorMessage) const
{
    if (!validate(note, errorMessage))
        return false;
    return inTransaction(errorMessage, [&] {
        // Собственикът е в самото условие: чужда бележка просто не се намира.
        QSqlQuery q;
        q.prepare(QStringLiteral("UPDATE notes SET body = ?, updated_at = datetime('now', 'localtime')"
                                 " WHERE id = ? AND student_email = ?"));
        q.addBindValue(note.body);
        q.addBindValue(note.id);
        q.addBindValue(normalized(studentEmail));
        if (!q.exec())
            return fail(errorMessage, QStringLiteral("Бележката не е записана: %1").arg(q.lastError().text()));
        if (q.numRowsAffected() != 1)
            return fail(errorMessage, QString());

        QSqlQuery del;
        del.prepare(QStringLiteral("DELETE FROM note_quotes WHERE note_id = ?"));
        del.addBindValue(note.id);
        if (!del.exec())
            return fail(errorMessage, QStringLiteral("Цитатите не са записани: %1").arg(del.lastError().text()));
        return insertQuotes(note.id, note.quotes, errorMessage);
    });
}

bool NoteRepository::remove(const QString &studentEmail, int noteId, QString *errorMessage) const
{
    QSqlQuery q;
    q.prepare(QStringLiteral("DELETE FROM notes WHERE id = ? AND student_email = ?")); // цитатите - CASCADE
    q.addBindValue(noteId);
    q.addBindValue(normalized(studentEmail));
    if (!q.exec())
        return fail(errorMessage, QStringLiteral("Бележката не е изтрита: %1").arg(q.lastError().text()));
    return true;
}
