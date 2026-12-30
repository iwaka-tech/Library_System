#include "editionsummary.h"

#include "sqlutil.h"

#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

namespace {

bool failSql(QString *errorMessage, const QSqlQuery &q)
{
    SqlUtil::setError(errorMessage, QStringLiteral("Резюмето не може да бъде записано: %1").arg(q.lastError().text()));
    return false;
}

} // namespace

std::optional<EditionSummary> EditionSummaryRepository::find(int editionId) const
{
    QSqlQuery q;
    q.prepare(QStringLiteral("SELECT body, model, created_on FROM edition_summaries WHERE edition_id = ?"));
    q.addBindValue(editionId);
    if (!q.exec() || !q.next())
        return std::nullopt;
    EditionSummary s;
    s.text = q.value(0).toString();
    s.model = q.value(1).toString();
    s.createdOn = SqlUtil::dateFromSql(q.value(2));
    q.prepare(QStringLiteral("SELECT name, url FROM edition_summary_sources WHERE edition_id = ? ORDER BY position"));
    q.addBindValue(editionId);
    if (q.exec())
        while (q.next())
            s.sources.append({q.value(0).toString(), q.value(1).toString()});
    return s;
}

bool EditionSummaryRepository::save(int editionId, const EditionSummary &summary, QString *errorMessage) const
{
    // Резюмето и източниците му са едно цяло: или всичко, или нищо.
    QSqlDatabase db = QSqlDatabase::database();
    db.transaction();
    QSqlQuery q;
    const auto insertAll = [&] {
        q.prepare(QStringLiteral("DELETE FROM edition_summaries WHERE edition_id = ?")); // източниците - с CASCADE
        q.addBindValue(editionId);
        if (!q.exec())
            return false;
        q.prepare(QStringLiteral("INSERT INTO edition_summaries (edition_id, body, model) VALUES (?, ?, ?)"));
        q.addBindValue(editionId);
        q.addBindValue(summary.text.trimmed());
        q.addBindValue(summary.model.isNull() ? QStringLiteral("") : summary.model);
        if (!q.exec())
            return false;
        q.prepare(QStringLiteral("INSERT INTO edition_summary_sources (edition_id, position, name, url)"
                                 " VALUES (?, ?, ?, ?)"));
        for (int i = 0; i < summary.sources.size(); ++i) {
            const SummarySource &s = summary.sources.at(i);
            q.addBindValue(editionId);
            q.addBindValue(i + 1);
            q.addBindValue(s.name);
            q.addBindValue(SqlUtil::nullIfEmpty(s.url));
            if (!q.exec())
                return false;
        }
        return true;
    };
    if (!insertAll() || !db.commit()) {
        failSql(errorMessage, q);
        db.rollback();
        return false;
    }
    return true;
}

bool EditionSummaryRepository::remove(int editionId, QString *errorMessage) const
{
    QSqlQuery q;
    q.prepare(QStringLiteral("DELETE FROM edition_summaries WHERE edition_id = ?"));
    q.addBindValue(editionId);
    return q.exec() || failSql(errorMessage, q);
}
