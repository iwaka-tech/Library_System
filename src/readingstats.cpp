#include "readingstats.h"

#include "sqlutil.h"

#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariantList>

using SqlUtil::setError;

namespace {

bool run(QSqlQuery &q, const QString &sql, const QVariantList &binds, QString *errorMessage)
{
    q.prepare(sql);
    for (const QVariant &v : binds)
        q.addBindValue(v);
    if (!q.exec()) {
        setError(errorMessage, q.lastError().text());
        return false;
    }
    return true;
}

// По едно JOIN за всяко условие (p0, p1, ...): редът остава само ако има
// ВСИЧКИ избрани стойности. Самите стойности се връщат отделно (binds) -
// подават се като параметри, никога не се "залепват" в текста на заявката.
QString joinProfile(const StatsFilter &filter, const QString &table, const QString &condition, QVariantList &binds)
{
    QString sql;
    int n = 0;
    for (auto it = filter.profile.constBegin(); it != filter.profile.constEnd(); ++it, ++n) {
        sql += QStringLiteral(" JOIN %1 p%2 ON p%2.%3 AND p%2.field_id = ? AND p%2.value = ?")
                   .arg(table, QString::number(n), condition);
        binds << it.key() << it.value();
    }
    return sql;
}

// Колко студенти има в избраната група (по профилите им в момента).
int groupSize(const StatsFilter &filter)
{
    QVariantList binds;
    const QString sql = QStringLiteral("SELECT COUNT(*) FROM students s")
                        + joinProfile(filter, QStringLiteral("student_values"),
                                      QStringLiteral("student_email = s.email"), binds);
    QSqlQuery q;
    return run(q, sql, binds, nullptr) && q.next() ? q.value(0).toInt() : 0;
}

// Общата част на всички заявки: FROM + JOIN + WHERE според филтъра.
QString fromWhere(const StatsFilter &filter, QVariantList &binds)
{
    QString sql = QStringLiteral(" FROM reading_sessions r JOIN e_editions e ON e.id = r.edition_id")
                  + joinProfile(filter, QStringLiteral("reading_session_groups"),
                                QStringLiteral("session_id = r.id"), binds)
                  + QStringLiteral(" WHERE 1 = 1");
    // Проверката е тук, а не в прозореца - така важи за всяка справка.
    if (ReadingStats().groupTooSmall(filter))
        sql += QStringLiteral(" AND 0");
    // Датите се пазят като текст 'гггг-ММ-ддTчч:мм:сс' - сравнението на
    // такъв текст подрежда и по време. "До" включително = "< следващия ден".
    if (filter.from.isValid()) {
        sql += QStringLiteral(" AND r.started_at >= ?");
        binds << filter.from.toString(Qt::ISODate);
    }
    if (filter.to.isValid()) {
        sql += QStringLiteral(" AND r.started_at < ?");
        binds << filter.to.addDays(1).toString(Qt::ISODate);
    }
    return sql;
}

QList<StatsRow> ranking(const QString &select, const QString &groupBy, const StatsFilter &filter, int limit,
                        bool withEditionColumns, QString *errorMessage)
{
    QVariantList binds;
    QString sql = select + QStringLiteral(", COUNT(*), SUM(r.minutes)") + fromWhere(filter, binds)
                  + QStringLiteral(" GROUP BY ") + groupBy
                  + QStringLiteral(" ORDER BY COUNT(*) DESC, SUM(r.minutes) DESC, 2");
    if (limit > 0) {
        sql += QStringLiteral(" LIMIT ?");
        binds << limit;
    }
    QSqlQuery q;
    QList<StatsRow> rows;
    if (!run(q, sql, binds, errorMessage))
        return rows;
    const int base = withEditionColumns ? 4 : 2;
    while (q.next()) {
        StatsRow row;
        row.id = q.value(0).toInt();
        row.name = q.value(1).toString();
        if (withEditionColumns) {
            row.author = q.value(2).toString();
            row.category = q.value(3).toString();
        }
        row.sessions = q.value(base).toInt();
        row.minutes = q.value(base + 1).toInt();
        rows.append(row);
    }
    return rows;
}

// Брой сесии по strftime формат ('%w' ден, '%H' час), разпределени в size клетки.
QList<int> histogram(const StatsFilter &filter, const QString &format, int size, QString *errorMessage)
{
    QList<int> counts(size, 0);
    QVariantList binds;
    const QString where = fromWhere(filter, binds);
    QSqlQuery q;
    if (!run(q, QStringLiteral("SELECT CAST(strftime('%1', r.started_at) AS INTEGER), COUNT(*)").arg(format)
                    + where + QStringLiteral(" GROUP BY 1"),
             binds, errorMessage))
        return counts;
    while (q.next()) {
        int index = q.value(0).toInt();
        if (format == QLatin1String("%w"))
            index = (index + 6) % 7; // SQLite: 0 = неделя; при нас 0 = понеделник
        if (index >= 0 && index < size)
            counts[index] = q.value(1).toInt();
    }
    return counts;
}

} // namespace

bool ReadingStats::groupTooSmall(const StatsFilter &filter) const
{
    return !filter.profile.isEmpty() && groupSize(filter) < MinGroupSize;
}

bool ReadingStats::recordSession(const QString &studentEmail, int editionId, const QDateTime &startedAt, int minutes,
                                 QString *errorMessage, const QString &clientId, bool *duplicate) const
{
    if (duplicate)
        *duplicate = false;
    if (!startedAt.isValid() || startedAt > QDateTime::currentDateTime().addSecs(300)) {
        setError(errorMessage, QStringLiteral("Невалидно време на четене."));
        return false;
    }
    if (minutes < 0 || minutes > 24 * 60) {
        setError(errorMessage, QStringLiteral("Времето за четене трябва да е между 0 и 1440 минути."));
        return false;
    }
    if (clientId.size() > 64) {
        setError(errorMessage, QStringLiteral("Невалиден номер на сесията."));
        return false;
    }
    const QString email = studentEmail.trimmed().toLower();
    QSqlQuery student;
    if (!run(student, QStringLiteral("SELECT 1 FROM students WHERE email = ?"), {email}, errorMessage))
        return false;
    if (!student.next()) {
        setError(errorMessage, QStringLiteral("Сесията не е записана: непознат студент."));
        return false;
    }
    student.finish();

    // Сесията и групата ѝ се записват заедно или никак.
    QSqlDatabase db = QSqlDatabase::database();
    db.transaction();
    QString error;
    // Минутите на началото се изпускат: за справките стига часът, а с точното
    // време сесията би могла да се свърже с нечий вход в системата.
    // ON CONFLICT ... DO NOTHING: същият client_id втори път не е грешка,
    // просто не се записва (вж. "repeated" по-долу).
    QSqlQuery q;
    bool ok = run(q, QStringLiteral("INSERT INTO reading_sessions (edition_id, started_at, minutes, client_id)"
                                    " VALUES (?, ?, ?, ?) ON CONFLICT(client_id) DO NOTHING"),
                  {editionId, startedAt.toString(QStringLiteral("yyyy-MM-ddTHH:00:00")), minutes,
                   clientId.isEmpty() ? QVariant() : QVariant(clientId)},
                  &error);
    const bool repeated = ok && q.numRowsAffected() == 0;
    if (ok && !repeated) {
        QSqlQuery groups;
        ok = run(groups, QStringLiteral("INSERT INTO reading_session_groups (session_id, field_id, value)"
                                        " SELECT ?, v.field_id, v.value FROM student_values v"
                                        " JOIN student_fields f ON f.id = v.field_id AND f.kind = 'choice'"
                                        " WHERE v.student_email = ?"),
                 {q.lastInsertId(), email}, &error);
    }
    if (!ok || !db.commit()) {
        if (error.isEmpty())
            error = db.lastError().text();
        db.rollback();
        // Външният ключ отказва непознато издание.
        setError(errorMessage, QStringLiteral("Сесията не е записана (непознато издание?): %1").arg(error));
        return false;
    }
    if (duplicate)
        *duplicate = repeated;
    return true;
}

bool ReadingStats::saveProgress(const QString &studentEmail, int editionId, const QString &position,
                                QString *errorMessage) const
{
    if (position.trimmed().isEmpty() || position.size() > 200) {
        setError(errorMessage, QStringLiteral("Невалидна позиция в изданието."));
        return false;
    }
    QSqlQuery q;
    q.prepare(QStringLiteral("INSERT INTO reading_progress (student_email, edition_id, position) VALUES (?, ?, ?)"
                             " ON CONFLICT(student_email, edition_id) DO UPDATE SET position = excluded.position,"
                             " updated_at = datetime('now', 'localtime')"));
    q.addBindValue(studentEmail.trimmed().toLower());
    q.addBindValue(editionId);
    q.addBindValue(position.trimmed());
    if (!q.exec()) {
        setError(errorMessage, QStringLiteral("Позицията не е записана: %1").arg(q.lastError().text()));
        return false;
    }
    return true;
}

QString ReadingStats::progress(const QString &studentEmail, int editionId) const
{
    QSqlQuery q;
    q.prepare(QStringLiteral("SELECT position FROM reading_progress WHERE student_email = ? AND edition_id = ?"));
    q.addBindValue(studentEmail.trimmed().toLower());
    q.addBindValue(editionId);
    return q.exec() && q.next() ? q.value(0).toString() : QString();
}

std::optional<StatsSummary> ReadingStats::summary(const StatsFilter &filter, QString *errorMessage) const
{
    QVariantList binds;
    const QString sql = QStringLiteral("SELECT COUNT(*), COUNT(DISTINCT r.edition_id), COALESCE(SUM(r.minutes), 0)")
                        + fromWhere(filter, binds);
    QSqlQuery q;
    if (!run(q, sql, binds, errorMessage) || !q.next())
        return std::nullopt;
    StatsSummary s;
    s.sessions = q.value(0).toInt();
    s.editions = q.value(1).toInt();
    s.minutes = q.value(2).toInt();
    return s;
}

QList<StatsRow> ReadingStats::topEditions(const StatsFilter &filter, int limit, QString *errorMessage) const
{
    return ranking(QStringLiteral("SELECT e.id, e.title, COALESCE(e.author, ''),"
                                  " COALESCE((SELECT name FROM categories c WHERE c.id = e.category_id), '')"),
                   QStringLiteral("e.id"), filter, limit, true, errorMessage);
}

QList<StatsRow> ReadingStats::authors(const StatsFilter &filter, int limit, QString *errorMessage) const
{
    // Авторът е текст в изданието, а не отделна таблица - групираме по него.
    return ranking(QStringLiteral("SELECT 0, COALESCE(NULLIF(trim(e.author), ''), '(без автор)')"), QStringLiteral("2"),
                   filter, limit, false, errorMessage);
}

QList<StatsRow> ReadingStats::categories(const StatsFilter &filter, QString *errorMessage) const
{
    QList<StatsRow> rows = ranking(
        QStringLiteral("SELECT COALESCE(e.category_id, 0),"
                       " COALESCE((SELECT name FROM categories c WHERE c.id = e.category_id), '')"),
        QStringLiteral("e.category_id"), filter, 0, false, errorMessage);
    for (StatsRow &row : rows)
        if (row.name.isEmpty())
            row.name = QStringLiteral("(без категория)");
    return rows;
}

QList<int> ReadingStats::byWeekday(const StatsFilter &filter, QString *errorMessage) const
{
    return histogram(filter, QStringLiteral("%w"), 7, errorMessage);
}

QList<int> ReadingStats::byHour(const StatsFilter &filter, QString *errorMessage) const
{
    return histogram(filter, QStringLiteral("%H"), 24, errorMessage);
}

QString ReadingStats::formatMinutes(int minutes)
{
    if (minutes < 60)
        return QStringLiteral("%1 мин").arg(minutes);
    return QStringLiteral("%1 ч %2 мин").arg(minutes / 60).arg(minutes % 60, 2, 10, QLatin1Char('0'));
}
