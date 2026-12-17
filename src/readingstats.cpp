#include "readingstats.h"

#include "sqlutil.h"

#include <QSqlError>
#include <QSqlQuery>
#include <QVariantList>

using SqlUtil::setError;

namespace {

// Общата част на всички заявки: FROM + JOIN + WHERE според филтъра.
// Стойностите се връщат отделно (binds) - подават се като параметри,
// никога не се "залепват" в текста на заявката.
QString fromWhere(const StatsFilter &filter, QVariantList &binds)
{
    QString sql = QStringLiteral(" FROM reading_sessions r JOIN e_editions e ON e.id = r.edition_id");
    // По едно JOIN за всяко условие (sv0, sv1, ...): редът остава само ако
    // студентът има всички търсени стойности в профила си.
    int n = 0;
    for (auto it = filter.profile.constBegin(); it != filter.profile.constEnd(); ++it, ++n) {
        sql += QStringLiteral(" JOIN student_values sv%1 ON sv%1.student_email = r.student_email"
                              " AND sv%1.field_id = ? AND sv%1.value = ?").arg(n);
        binds << it.key() << it.value();
    }
    sql += QStringLiteral(" WHERE 1 = 1");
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

QList<StatsRow> ranking(const QString &select, const QString &groupBy, const StatsFilter &filter, int limit,
                        bool withEditionColumns, QString *errorMessage)
{
    QVariantList binds;
    QString sql = select + QStringLiteral(", COUNT(*), COUNT(DISTINCT r.student_email), SUM(r.minutes)")
                  + fromWhere(filter, binds) + QStringLiteral(" GROUP BY ") + groupBy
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
        row.students = q.value(base + 1).toInt();
        row.minutes = q.value(base + 2).toInt();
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

bool ReadingStats::recordSession(const QString &studentEmail, int editionId, const QDateTime &startedAt, int minutes,
                                 QString *errorMessage) const
{
    if (!startedAt.isValid() || startedAt > QDateTime::currentDateTime().addSecs(300)) {
        setError(errorMessage, QStringLiteral("Невалидно време на четене."));
        return false;
    }
    if (minutes < 0 || minutes > 24 * 60) {
        setError(errorMessage, QStringLiteral("Времето за четене трябва да е между 0 и 1440 минути."));
        return false;
    }
    QSqlQuery q;
    q.prepare(QStringLiteral("INSERT INTO reading_sessions (student_email, edition_id, started_at, minutes)"
                             " VALUES (?, ?, ?, ?)"));
    q.addBindValue(studentEmail.trimmed().toLower());
    q.addBindValue(editionId);
    q.addBindValue(startedAt.toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss")));
    q.addBindValue(minutes);
    if (!q.exec()) {
        // Външните ключове отказват непознат студент или издание.
        setError(errorMessage, QStringLiteral("Сесията не е записана (непознат студент или издание): %1")
                                   .arg(q.lastError().text()));
        return false;
    }
    return true;
}

std::optional<StatsSummary> ReadingStats::summary(const StatsFilter &filter, QString *errorMessage) const
{
    QVariantList binds;
    const QString sql = QStringLiteral("SELECT COUNT(*), COUNT(DISTINCT r.student_email), COUNT(DISTINCT r.edition_id),"
                                       " COALESCE(SUM(r.minutes), 0)")
                        + fromWhere(filter, binds);
    QSqlQuery q;
    if (!run(q, sql, binds, errorMessage) || !q.next())
        return std::nullopt;
    StatsSummary s;
    s.sessions = q.value(0).toInt();
    s.students = q.value(1).toInt();
    s.editions = q.value(2).toInt();
    s.minutes = q.value(3).toInt();
    return s;
}

QList<StatsRow> ReadingStats::topEditions(const StatsFilter &filter, int limit, QString *errorMessage) const
{
    return ranking(QStringLiteral("SELECT e.id, e.title, COALESCE(e.author, ''),"
                                  " COALESCE((SELECT name FROM categories c WHERE c.id = e.category_id), '')"),
                   QStringLiteral("e.id"), filter, limit, true, errorMessage);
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
