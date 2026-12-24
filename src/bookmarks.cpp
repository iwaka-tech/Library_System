#include "bookmarks.h"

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

} // namespace

std::optional<QList<Bookmark>> BookmarkRepository::all(const QString &studentEmail, int editionId,
                                                       QString *errorMessage) const
{
    QSqlQuery q;
    // CAST: подредба като числа - иначе "100" би било преди "12".
    q.prepare(QStringLiteral("SELECT position, COALESCE(note, ''), created_at FROM bookmarks"
                             " WHERE student_email = ? AND edition_id = ?"
                             " ORDER BY CAST(position AS INTEGER), position"));
    q.addBindValue(normalized(studentEmail));
    q.addBindValue(editionId);
    if (!q.exec()) {
        fail(errorMessage, QStringLiteral("Отметките не могат да бъдат прочетени: %1").arg(q.lastError().text()));
        return std::nullopt;
    }
    QList<Bookmark> list;
    while (q.next())
        list.append({q.value(0).toString(), q.value(1).toString(), q.value(2).toString()});
    return list;
}

bool BookmarkRepository::save(const QString &studentEmail, int editionId, const QString &position,
                              const QString &note, QString *errorMessage) const
{
    const QString place = position.trimmed();
    if (place.isEmpty() || place.size() > 200)
        return fail(errorMessage, QStringLiteral("Невалидно място за отметка."));
    if (note.trimmed().size() > MaxNoteLength)
        return fail(errorMessage, QStringLiteral("Бележката е до %1 знака.").arg(MaxNoteLength));

    // Ограничението е за НОВИ отметки - бележката на стара се сменя винаги.
    QSqlQuery count;
    count.prepare(QStringLiteral("SELECT COUNT(*) FROM bookmarks"
                                 " WHERE student_email = ? AND edition_id = ? AND position <> ?"));
    count.addBindValue(normalized(studentEmail));
    count.addBindValue(editionId);
    count.addBindValue(place);
    if (count.exec() && count.next() && count.value(0).toInt() >= MaxPerEdition)
        return fail(errorMessage, QStringLiteral("Най-много %1 отметки в едно издание.").arg(MaxPerEdition));

    QSqlQuery q;
    q.prepare(QStringLiteral("INSERT INTO bookmarks (student_email, edition_id, position, note) VALUES (?, ?, ?, ?)"
                             " ON CONFLICT(student_email, edition_id, position) DO UPDATE SET note = excluded.note"));
    q.addBindValue(normalized(studentEmail));
    q.addBindValue(editionId);
    q.addBindValue(place);
    q.addBindValue(note.trimmed().isEmpty() ? QVariant() : QVariant(note.trimmed()));
    if (!q.exec())
        return fail(errorMessage, QStringLiteral("Отметката не е записана: %1").arg(q.lastError().text()));
    return true;
}

bool BookmarkRepository::remove(const QString &studentEmail, int editionId, const QString &position,
                                QString *errorMessage) const
{
    QSqlQuery q;
    q.prepare(QStringLiteral("DELETE FROM bookmarks WHERE student_email = ? AND edition_id = ? AND position = ?"));
    q.addBindValue(normalized(studentEmail));
    q.addBindValue(editionId);
    q.addBindValue(position.trimmed());
    if (!q.exec())
        return fail(errorMessage, QStringLiteral("Отметката не е изтрита: %1").arg(q.lastError().text()));
    return true;
}
