// Scopus през Scopus Search API на Elsevier.
// https://dev.elsevier.com/documentation/ScopusSearchAPI.wadl
//
// Достъп: безплатен ключ (dev.elsevier.com), но ключът сам по себе си не
// стига. Elsevier проверява и мрежата, от която идва заявката - трябва да е
// на университет с абонамент. Извън нея помага код на университета
// ("institutional token"), който библиотеката иска от Elsevier.
//
// Условия на Elsevier за общо търсене (dev.elsevier.com/federated_search.html):
//  - само хора от абонираната организация - затова входът е с @trakia-uni.bg;
//  - без резюмета и цитирана литература;
//  - всеки резултат е отбелязан като "Scopus" и води към записа си там;
//  - без трайно съхраняване на резултатите (вж. SearchCache).

#include "literaturesource.h"

#include <QHash>
#include <QJsonDocument>

namespace {

class ScopusSource : public LiteratureSource
{
public:
    ScopusSource(QUrl baseUrl, QString university)
        : m_baseUrl(std::move(baseUrl))
        , m_university(std::move(university))
    {
    }

    QString key() const override { return QStringLiteral("scopus"); }
    QString name() const override { return QStringLiteral("Scopus"); }
    QString host() const override { return QStringLiteral("scopus.com"); }
    Filters filters() const override { return AllFilters; }
    QStringList types() const override
    {
        return {QStringLiteral("article"), QStringLiteral("review"), QStringLiteral("book"),
                QStringLiteral("book-chapter"), QStringLiteral("conference-paper")};
    }
    bool ready(const SearchKeys &keys) const override { return !keys.scopusKey.isEmpty(); }
    int intervalMs(const SearchKeys &) const override { return 120; } // до 9 заявки в секунда

    std::optional<Page> search(const SearchQuery &query, const SearchKeys &keys, const Fetch &fetch,
                               SourceError *error) const override;

private:
    QString queryText(const SearchQuery &query) const;
    static FoundWork parse(const QJsonObject &entry);

    QUrl m_baseUrl;
    QString m_university;
};

// Нашият вид -> кодът на Scopus.
const QHash<QString, QString> &typeCodes()
{
    static const QHash<QString, QString> codes{
        {QStringLiteral("article"), QStringLiteral("ar")},      {QStringLiteral("review"), QStringLiteral("re")},
        {QStringLiteral("book"), QStringLiteral("bk")},         {QStringLiteral("book-chapter"), QStringLiteral("ch")},
        {QStringLiteral("conference-paper"), QStringLiteral("cp")},
    };
    return codes;
}

// FIELD(a) OR FIELD(b): OR е между отделните FIELD(), а не вътре в скобите.
QString anyOf(const QString &field, const QStringList &values)
{
    QStringList parts;
    for (const QString &v : values)
        parts << QStringLiteral("%1(%2)").arg(field, v);
    return parts.size() == 1 ? parts.first() : QLatin1Char('(') + parts.join(QStringLiteral(" OR ")) + QLatin1Char(')');
}

QString ScopusSource::queryText(const SearchQuery &query) const
{
    QStringList parts;
    if (!query.doi.isEmpty()) {
        parts << QStringLiteral("DOI(\"%1\")").arg(query.doi);
    } else {
        SearchSyntax syntax;
        syntax.notOperator = QStringLiteral(" AND NOT ");
        // {c++} = точно така, със знаците; в кавички Scopus ги пренебрегва.
        syntax.word = [](const QString &w) { return isSymbolWord(w) ? QLatin1Char('{') + w + QLatin1Char('}') : w; };
        syntax.phrase = [](const QString &p) {
            const bool exact = !findSymbolWord({SearchNode::Kind::Phrase, p, {}}).isEmpty();
            return exact ? QLatin1Char('{') + p + QLatin1Char('}') : QLatin1Char('"') + p + QLatin1Char('"');
        };
        // Заглавие, резюме, ключови думи и автори.
        parts << QStringLiteral("TITLE-ABS-KEY-AUTH(%1)").arg(writeSearch(*query.words, syntax));
    }

    QStringList codes;
    for (const QString &t : query.types)
        if (const QString code = typeCodes().value(t); !code.isEmpty())
            codes << code;
    if (!codes.isEmpty())
        parts << anyOf(QStringLiteral("DOCTYPE"), codes);
    if (query.yearFrom)
        parts << QStringLiteral("PUBYEAR > %1").arg(query.yearFrom - 1);
    if (query.yearTo)
        parts << QStringLiteral("PUBYEAR < %1").arg(query.yearTo + 1);

    static const QHash<QString, QString> languageNames{
        {QStringLiteral("bg"), QStringLiteral("bulgarian")}, {QStringLiteral("en"), QStringLiteral("english")},
        {QStringLiteral("ru"), QStringLiteral("russian")},   {QStringLiteral("de"), QStringLiteral("german")},
        {QStringLiteral("fr"), QStringLiteral("french")},    {QStringLiteral("es"), QStringLiteral("spanish")},
    };
    QStringList languages;
    for (const QString &l : query.languages)
        if (const QString name = languageNames.value(l); !name.isEmpty())
            languages << name;
    if (!languages.isEmpty())
        parts << anyOf(QStringLiteral("LANGUAGE"), languages);

    // Областите на OpenAlex (11..36) са самата класификация на Scopus (ASJC),
    // затова съответствието е едно към едно.
    static const QHash<int, QString> areas{
        {11, "AGRI"}, {12, "ARTS"}, {13, "BIOC"}, {14, "BUSI"}, {15, "CENG"}, {16, "CHEM"}, {17, "COMP"},
        {18, "DECI"}, {19, "EART"}, {20, "ECON"}, {21, "ENER"}, {22, "ENGI"}, {23, "ENVI"}, {24, "IMMU"},
        {25, "MATE"}, {26, "MATH"}, {27, "MEDI"}, {28, "NEUR"}, {29, "NURS"}, {30, "PHAR"}, {31, "PHYS"},
        {32, "PSYC"}, {33, "SOCI"}, {34, "VETE"}, {35, "DENT"}, {36, "HEAL"},
    };
    QStringList subjects;
    for (int f : query.fields)
        if (const QString area = areas.value(f); !area.isEmpty())
            subjects << area;
    if (!subjects.isEmpty())
        parts << anyOf(QStringLiteral("SUBJAREA"), subjects);

    if (query.openAccessOnly)
        parts << QStringLiteral("OPENACCESS(1)");
    if (query.universityOnly)
        parts << QStringLiteral("AFFIL(\"%1\")").arg(m_university);
    return parts.join(QStringLiteral(" AND "));
}

FoundWork ScopusSource::parse(const QJsonObject &entry)
{
    const auto text = [&entry](const char *name) { return entry.value(QLatin1String(name)).toVariant().toString(); };
    FoundWork w;
    w.id = text("eid");
    w.title = text("dc:title");
    if (const QString first = text("dc:creator"); !first.isEmpty())
        w.authors << first;
    w.firstAuthorOnly = !w.authors.isEmpty();
    w.year = text("prism:coverDate").left(4).toInt();
    w.venue = text("prism:publicationName");
    w.type = typeCodes().key(text("subtype"));
    w.doi = text("prism:doi");
    w.citedBy = text("citedby-count").toInt();
    w.openAccess = entry.value(QStringLiteral("openaccessFlag")).toBool() || text("openaccess") == QLatin1String("1");
    for (const QJsonValue &v : entry.value(QStringLiteral("link")).toArray()) {
        const QJsonObject link = v.toObject();
        if (link.value(QStringLiteral("@ref")).toString() == QLatin1String("scopus"))
            w.url = link.value(QStringLiteral("@href")).toString();
    }
    return w;
}

std::optional<LiteratureSource::Page> ScopusSource::search(const SearchQuery &query, const SearchKeys &keys,
                                                           const Fetch &fetch, SourceError *error) const
{
    Request request;
    request.url = m_baseUrl;
    request.url.setPath(m_baseUrl.path() + QStringLiteral("/content/search/scopus"));
    QUrlQuery q;
    addParam(q, "query", queryText(query));
    addParam(q, "view", QStringLiteral("STANDARD"));
    addParam(q, "start", QString::number((query.page - 1) * SearchQuery::PageSize));
    addParam(q, "count", QString::number(SearchQuery::PageSize));
    addParam(q, "sort", query.sort == QLatin1String("newest")  ? QStringLiteral("-coverDate")
                        : query.sort == QLatin1String("cited") ? QStringLiteral("-citedby-count")
                                                               : QStringLiteral("relevancy"));
    request.url.setQuery(q);
    // Ключът е в заглавие, а не в адреса: адресите се записват в дневници.
    request.headers = {{"X-ELS-APIKey", keys.scopusKey.toLatin1()}, {"Accept", "application/json"}};
    if (!keys.scopusToken.isEmpty())
        request.headers.append({"X-ELS-Insttoken", keys.scopusToken.toLatin1()});

    const HttpFetcher::Result r = fetch(request);
    if (r.status == 401 || r.status == 403) {
        // Ключът е наред, но мрежата не е на университет с абонамент.
        if (r.body.contains("AUTHORIZATION_ERROR") || r.status == 403)
            return fail(error, "network", QStringLiteral("Scopus търси само от мрежата на университета."));
        return fail(error, "key", QStringLiteral("Scopus не приема ключа на библиотеката."));
    }
    if (!r.ok())
        return failHttp(error, name(), r);
    const QJsonObject found = QJsonDocument::fromJson(r.body).object().value(QStringLiteral("search-results")).toObject();
    if (found.isEmpty())
        return failHttp(error, name(), {});

    Page page;
    page.total = found.value(QStringLiteral("opensearch:totalResults")).toVariant().toDouble();
    for (const QJsonValue &v : found.value(QStringLiteral("entry")).toArray()) {
        const QJsonObject entry = v.toObject();
        // Без резултати Scopus връща един "запис" с поле error.
        if (!entry.contains(QStringLiteral("error")))
            page.results.append(parse(entry).toJson());
    }
    return page;
}

} // namespace

std::unique_ptr<LiteratureSource> makeScopusSource(const QUrl &baseUrl, const QString &university)
{
    return std::make_unique<ScopusSource>(baseUrl, university);
}
