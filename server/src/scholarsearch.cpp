#include "scholarsearch.h"

#include <QJsonDocument>
#include <QMap>

#include <vector>

namespace {
constexpr int CacheSeconds = 6 * 3600;
constexpr int CacheMaxEntries = 300;
constexpr int TimeoutMs = 8000;
} // namespace

ScholarSearch::ScholarSearch(const HttpFetcher &fetcher, const SearchKeysFile &keys, QUrl baseUrl, QString institutionId)
    : m_fetcher(fetcher)
    , m_keys(keys)
    , m_baseUrl(std::move(baseUrl))
    , m_institutionId(std::move(institutionId))
    , m_cache(CacheSeconds, CacheMaxEntries)
{
}

QString ScholarSearch::filterString(const SearchQuery &query, const QString &without) const
{
    // Отделните филтри се съединяват със запетая (И), а стойностите на
    // един филтър - с "|" (ИЛИ): type:article|book = статия ИЛИ книга.
    QStringList parts;
    if (!query.doi.isEmpty())
        parts << QStringLiteral("doi:") + query.doi;
    if (query.openAccessOnly)
        parts << QStringLiteral("is_oa:true");
    if (!query.types.isEmpty() && without != QLatin1String("type"))
        parts << QStringLiteral("type:") + query.types.join(QLatin1Char('|'));
    if (query.yearFrom && query.yearTo)
        parts << QStringLiteral("publication_year:%1-%2").arg(query.yearFrom).arg(query.yearTo);
    else if (query.yearFrom)
        parts << QStringLiteral("publication_year:>%1").arg(query.yearFrom - 1);
    else if (query.yearTo)
        parts << QStringLiteral("publication_year:<%1").arg(query.yearTo + 1);
    if (!query.languages.isEmpty())
        parts << QStringLiteral("language:") + query.languages.join(QLatin1Char('|'));
    if (!query.fields.isEmpty() && without != QLatin1String("field")) {
        QStringList ids;
        for (int f : query.fields)
            ids << QString::number(f);
        parts << QStringLiteral("primary_topic.field.id:") + ids.join(QLatin1Char('|'));
    }
    if (query.universityOnly && !m_institutionId.isEmpty())
        parts << QStringLiteral("authorships.institutions.lineage:") + m_institutionId;
    return parts.join(QLatin1Char(','));
}

QUrl ScholarSearch::requestUrl(const SearchQuery &query, const QString &apiKey, const QString &groupBy) const
{
    QUrl url = m_baseUrl;
    url.setPath(url.path() + QStringLiteral("/works"));
    QUrlQuery q;
    if (query.words) {
        SearchSyntax syntax;
        syntax.word = [](const QString &w) {
            if (!isSymbolWord(w))
                return w;
            // "c++" се различава от "c" само в кавички, а "c#" - и така не.
            return w.contains(QLatin1Char('#')) ? QStringLiteral("(%1sharp OR \"%1 sharp\")").arg(w.left(1))
                                                : QLatin1Char('"') + w + QLatin1Char('"');
        };
        const QString text = writeSearch(*query.words, syntax);
        // Обикновеното търсене намира и другите форми на думата; "bruc*"
        // OpenAlex приема само в точното.
        addParam(q, text.contains(QLatin1Char('*')) ? "search.exact" : "search", text);
    }
    // Броячът на вид се смята без филтъра по вид, броячът на област - без
    // филтъра по област (вж. filterString).
    QString without;
    if (groupBy == QLatin1String("type"))
        without = QStringLiteral("type");
    else if (!groupBy.isEmpty())
        without = QStringLiteral("field");
    const QString filter = filterString(query, without);
    if (!filter.isEmpty())
        addParam(q, "filter", filter);
    if (!groupBy.isEmpty()) {
        // Броячи: колко резултата има за всеки вид / област.
        addParam(q, "group_by", groupBy);
    } else {
        addParam(q, "page", QString::number(query.page));
        addParam(q, "per-page", QString::number(SearchQuery::PageSize));
        // Само нужните полета - по-малък и по-бърз отговор.
        addParam(q, "select",
                 QStringLiteral("id,doi,display_name,publication_year,authorships,primary_location,"
                                "open_access,cited_by_count,type,abstract_inverted_index,language"));
        if (query.sort == QLatin1String("newest"))
            addParam(q, "sort", QStringLiteral("publication_date:desc"));
        else if (query.sort == QLatin1String("cited"))
            addParam(q, "sort", QStringLiteral("cited_by_count:desc"));
    }
    // Ключът дава собствен дневен лимит на OpenAlex. Пази се само на сървъра.
    if (!apiKey.isEmpty())
        addParam(q, "api_key", apiKey);
    url.setQuery(q);
    return url;
}

QString ScholarSearch::abstractFromInvertedIndex(const QJsonObject &index)
{
    QMap<int, QString> words; // позиция -> дума (QMap е подреден)
    for (auto it = index.constBegin(); it != index.constEnd(); ++it)
        for (const QJsonValue &pos : it.value().toArray())
            words.insert(pos.toInt(), it.key());
    return QStringList(words.values()).join(QLatin1Char(' '));
}

QJsonObject ScholarSearch::normalize(const QJsonObject &work)
{
    const auto text = [&work](const char *name) { return work.value(QLatin1String(name)).toString(); };
    const QJsonObject openAccess = work.value(QStringLiteral("open_access")).toObject();
    FoundWork w;
    w.url = text("id"); // https://openalex.org/W123
    w.id = w.url.section(QLatin1Char('/'), -1);
    w.title = text("display_name");
    for (const QJsonValue &a : work.value(QStringLiteral("authorships")).toArray())
        w.authors << a.toObject().value(QStringLiteral("author")).toObject().value(QStringLiteral("display_name")).toString();
    w.year = work.value(QStringLiteral("publication_year")).toInt();
    w.venue = work.value(QStringLiteral("primary_location")).toObject().value(QStringLiteral("source")).toObject()
                  .value(QStringLiteral("display_name")).toString();
    w.type = text("type");
    w.language = text("language");
    w.doi = text("doi");
    w.citedBy = work.value(QStringLiteral("cited_by_count")).toInt();
    w.openAccess = openAccess.value(QStringLiteral("is_oa")).toBool();
    if (w.openAccess)
        w.fullTextUrl = openAccess.value(QStringLiteral("oa_url")).toString();
    w.abstract = abstractFromInvertedIndex(work.value(QStringLiteral("abstract_inverted_index")).toObject());
    return w.toJson();
}

ScholarSearch::Facet ScholarSearch::startFacet(const SearchQuery &query, const QString &apiKey, const QString &name,
                                               const QString &groupBy) const
{
    // Броячите не зависят от подредбата и страницата - пазим ги отделно,
    // за да не се теглят пак при смяна на подредбата.
    Facet facet;
    facet.name = name;
    facet.groupBy = groupBy;
    facet.cacheKey = requestUrl(query, {}, groupBy).toString();
    if (const auto cached = m_cache.find(facet.cacheKey))
        facet.counts = cached->value(QStringLiteral("facet")).toArray();
    else
        facet.request = m_fetcher.start(requestUrl(query, apiKey, groupBy), TimeoutMs);
    return facet;
}

void ScholarSearch::finishFacet(Facet &facet) const
{
    if (facet.counts) // от кеша
        return;
    const HttpFetcher::Result r = facet.request.result();
    if (!r.ok())
        return;
    // {"group_by":[{"key":"article","count":123}, ...]}; ключът на областите
    // е адрес ("https://openalex.org/fields/27") - пазим само числото.
    QJsonArray out;
    for (const QJsonValue &g : QJsonDocument::fromJson(r.body).object().value(QStringLiteral("group_by")).toArray()) {
        const QJsonObject o = g.toObject();
        const QString key = o.value(QStringLiteral("key")).toString().section(QLatin1Char('/'), -1);
        // OpenAlex има и служебни видове ("erratum", "paratext") - те само пречат.
        if (facet.groupBy == QLatin1String("type") && !publicationTypes().contains(key))
            continue;
        out.append(QJsonObject{{QStringLiteral("key"), key}, {QStringLiteral("count"), o.value(QStringLiteral("count"))}});
    }
    m_cache.insert(facet.cacheKey, QJsonObject{{QStringLiteral("facet"), out}}, false); // не измества резултатите
    facet.counts = out;
}

std::optional<QJsonObject> ScholarSearch::search(const SearchQuery &query, SourceError *error) const
{
    const auto fail = [error](const char *code, const QString &message) {
        if (error)
            *error = SourceError{QString::fromLatin1(code), message};
        return std::nullopt;
    };
    const QString cacheKey = requestUrl(query, {}).toString(); // без api_key
    if (const auto cached = m_cache.find(cacheKey))
        return cached;

    // На първа страница - три заявки ЕДНОВРЕМЕННО: резултатите и броячите за
    // вид и област. startFacet само ги изпраща, а мрежовата нишка ги води
    // заедно, така че чакаме колкото най-бавната, а не сбора им.
    const QString apiKey = m_keys.current().openAlexKey;
    // "c++" OpenAlex подрежда добре, но го брои като "c" - десетки милиони
    // случайни статии. Тогава не даваме нито броя, нито броячите.
    const bool counted = !query.words || !writeSearch(*query.words).contains(QLatin1String("++"));
    std::vector<Facet> started;
    if (query.page == 1 && counted) {
        started.push_back(startFacet(query, apiKey, QStringLiteral("type"), QStringLiteral("type")));
        started.push_back(startFacet(query, apiKey, QStringLiteral("field"), QStringLiteral("primary_topic.field.id")));
    }
    const HttpFetcher::Result r = m_fetcher.get(requestUrl(query, apiKey), TimeoutMs);
    // Броячите не са задължителни: ако не дойдат, показваме само резултатите.
    QJsonObject facets;
    for (Facet &facet : started) {
        finishFacet(facet);
        if (facet.counts)
            facets.insert(facet.name, *facet.counts);
    }
    if (r.status == 429)
        return fail("limit", QStringLiteral("OpenAlex достигна лимита си за търсения. Опитайте пак след малко."));
    if (r.status == 503) // спира търсенето без ключ, докато е натоварен (вж. [openalex] в server-keys.ini)
        return fail("limit", QStringLiteral("OpenAlex е претоварен. Опитайте пак след малко."));
    const QJsonObject doc = QJsonDocument::fromJson(r.body).object();
    if (!r.ok() || !doc.contains(QStringLiteral("results")))
        return fail("down", QStringLiteral("OpenAlex не отговаря в момента."));

    QJsonArray results;
    for (const QJsonValue &w : doc.value(QStringLiteral("results")).toArray())
        results.append(normalize(w.toObject()));
    const QJsonObject value{
        {QStringLiteral("source"), QStringLiteral("openalex")},
        {QStringLiteral("total"), doc.value(QStringLiteral("meta")).toObject().value(QStringLiteral("count")).toDouble()},
        {QStringLiteral("page"), query.page},
        {QStringLiteral("pageSize"), SearchQuery::PageSize},
        {QStringLiteral("results"), results},
        {QStringLiteral("facets"), facets},
        {QStringLiteral("counted"), counted},
    };
    m_cache.insert(cacheKey, value);
    return value;
}
