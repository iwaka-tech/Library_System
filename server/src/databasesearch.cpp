#include "databasesearch.h"

#include <QMutexLocker>

#include <algorithm>
#include <thread>

using namespace std::chrono;

namespace {
constexpr int CacheSeconds = 30 * 60;
constexpr int CacheMaxEntries = 500;
constexpr int TimeoutMs = 12000; // ProQuest проверява достъпа по няколко секунди
constexpr milliseconds MaxWait(5000); // повече студентът не бива да чака реда си
constexpr seconds Pause(60);

const struct
{
    LiteratureSource::Filter filter;
    const char *key;     // името в уеб приложението
    const char *missing; // "Web of Science няма ..."
} filterNames[] = {
    {LiteratureSource::Types, "type", "филтър за този вид публикации"},
    {LiteratureSource::Years, "year", "филтър по година"},
    {LiteratureSource::Languages, "lang", "филтър по език"},
    {LiteratureSource::Fields, "field", "филтър по научна област"},
    {LiteratureSource::OpenAccess, "oa", "филтър за свободен пълен текст"},
    {LiteratureSource::University, "uni", "филтър по университет"},
    {LiteratureSource::MostCited, "cited", "подредба по цитирания"},
};

// Кое от избраното не може да спази базата. По-добре без нея, отколкото с
// резултати, които студентът изрично е изключил.
LiteratureSource::Filters unsupported(const LiteratureSource &source, const SearchQuery &q)
{
    using S = LiteratureSource;
    S::Filters used;
    used.setFlag(S::Years, q.yearFrom || q.yearTo);
    used.setFlag(S::Languages, !q.languages.isEmpty());
    used.setFlag(S::Fields, !q.fields.isEmpty());
    used.setFlag(S::OpenAccess, q.openAccessOnly);
    used.setFlag(S::University, q.universityOnly);
    used.setFlag(S::MostCited, q.sort == QLatin1String("cited"));
    S::Filters missing = used & ~source.filters();
    // От избраните видове стига базата да различава поне един: останалите
    // ги няма в нея, а показаното пак е само от избраното.
    const QStringList known = source.types();
    if (!q.types.isEmpty() && std::none_of(q.types.begin(), q.types.end(), [&](const QString &t) { return known.contains(t); }))
        missing |= S::Types;
    return missing;
}
} // namespace

DatabaseSearch::DatabaseSearch(const HttpFetcher &fetcher, const SearchKeysFile &keys,
                               std::vector<std::unique_ptr<LiteratureSource>> sources)
    : m_fetcher(fetcher)
    , m_keys(keys)
    , m_cache(CacheSeconds, CacheMaxEntries)
{
    for (auto &source : sources) {
        m_entries.push_back(std::make_unique<Entry>());
        m_entries.back()->source = std::move(source);
    }
}

QJsonObject DatabaseSearch::describe(const QString &key, const QString &name, bool ready,
                                     LiteratureSource::Filters filters, const QStringList &types)
{
    QJsonArray keys;
    for (const auto &f : filterNames)
        if (filters.testFlag(f.filter))
            keys.append(QLatin1String(f.key));
    return {{QStringLiteral("key"), key},
            {QStringLiteral("name"), name},
            {QStringLiteral("ready"), ready},
            {QStringLiteral("filters"), keys},
            {QStringLiteral("types"), QJsonArray::fromStringList(types)}};
}

QJsonArray DatabaseSearch::sources() const
{
    const SearchKeys keys = m_keys.current();
    QJsonArray list;
    for (const auto &e : m_entries)
        list.append(describe(e->source->key(), e->source->name(), e->source->ready(keys), e->source->filters(), e->source->types()));
    return list;
}

QString DatabaseSearch::keyForUrl(const QString &url) const
{
    const QString host = QUrl(url).host().toLower();
    for (const auto &e : m_entries)
        if (host == e->source->host() || host.endsWith(QLatin1Char('.') + e->source->host()))
            return e->source->key();
    return {};
}

// Всяка база казва колко заявки в секунда приема. Заявката си запазва час, а
// нишката ѝ изчаква дотогава. false = опашката е твърде дълга.
bool DatabaseSearch::waitTurn(Entry &entry, int intervalMs)
{
    steady_clock::time_point start;
    {
        QMutexLocker lock(&entry.mutex);
        const auto now = steady_clock::now();
        start = std::max(now, entry.nextStart);
        if (start - now > MaxWait)
            return false;
        entry.nextStart = start + milliseconds(intervalMs);
    }
    std::this_thread::sleep_until(start);
    return true;
}

std::optional<QJsonObject> DatabaseSearch::search(const QString &key, const SearchQuery &query, SourceError *error) const
{
    const auto fail = [error](const SourceError &reason) {
        if (error)
            *error = reason;
        return std::nullopt;
    };
    const auto found = std::find_if(m_entries.begin(), m_entries.end(),
                                    [&key](const auto &e) { return e->source->key() == key; });
    if (found == m_entries.end())
        return fail({QStringLiteral("unknown"), QStringLiteral("Няма такава база.")});
    Entry &entry = **found;
    const LiteratureSource &source = *entry.source;
    const SearchKeys keys = m_keys.current();
    if (!source.ready(keys))
        return fail({QStringLiteral("not_ready"), QStringLiteral("Библиотеката още не е включила търсенето в %1.").arg(source.name())});
    if (const auto missing = unsupported(source, query)) {
        QStringList names;
        for (const auto &f : filterNames)
            if (missing.testFlag(f.filter))
                names << QString::fromUtf8(f.missing);
        return fail({QStringLiteral("filters"), QStringLiteral("%1 няма %2.").arg(source.name(), names.join(QStringLiteral(", ")))});
    }
    const QString cacheKey = source.key() + QLatin1Char('\n') + query.signature();
    if (const auto cached = m_cache.find(cacheKey))
        return cached;
    {
        QMutexLocker lock(&entry.mutex);
        if (entry.pauseRevision == keys.revision && steady_clock::now() < entry.pausedUntil)
            return fail(entry.pauseReason);
    }

    bool tooBusy = false;
    SourceError reason;
    const auto page = source.search(query, keys, [&](const LiteratureSource::Request &r) {
        if (!waitTurn(entry, source.intervalMs(keys))) {
            tooBusy = true;
            return HttpFetcher::Result{};
        }
        return m_fetcher.request(r.url, r.headers, r.body, TimeoutMs);
    }, &reason);
    if (!page) {
        if (tooBusy)
            return fail({QStringLiteral("limit"), QStringLiteral("В момента много хора търсят в %1. Опитайте пак след малко.").arg(source.name())});
        // Изчерпан лимит, грешен ключ или чужда мрежа няма да се оправят
        // за секунда: за кратко отговаряме веднага, без да питаме базата.
        if (QStringList{QStringLiteral("limit"), QStringLiteral("key"), QStringLiteral("network")}.contains(reason.code)) {
            QMutexLocker lock(&entry.mutex);
            entry.pausedUntil = steady_clock::now() + Pause;
            entry.pauseReason = reason;
            entry.pauseRevision = keys.revision;
        }
        return fail(reason);
    }
    const QJsonObject value{{QStringLiteral("source"), source.key()},
                            {QStringLiteral("total"), page->total},
                            {QStringLiteral("page"), query.page},
                            {QStringLiteral("pageSize"), SearchQuery::PageSize},
                            {QStringLiteral("results"), page->results}};
    m_cache.insert(cacheKey, value);
    return value;
}
