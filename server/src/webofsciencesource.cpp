// Web of Science през Web of Science Starter API на Clarivate.
// https://developer.clarivate.com/apis/wos-starter
//
// Достъп: само ключ, мрежата няма значение. Пробният план е за всеки и е
// безплатен - 50 търсения на ден, без броя на цитиранията. С план за
// абониран университет са 5000 на ден и с цитиранията.
//
// Това API не различава език, научна област и свободен достъп, затова с тези
// филтри Web of Science не участва в търсенето (вж. filters()).

#include "literaturesource.h"

#include <QDate>
#include <QHash>
#include <QJsonDocument>
#include <QRegularExpression>

namespace {

class WebOfScienceSource : public LiteratureSource
{
public:
    WebOfScienceSource(QUrl baseUrl, QString university)
        : m_baseUrl(std::move(baseUrl))
        , m_university(std::move(university))
    {
    }

    QString key() const override { return QStringLiteral("wos"); }
    QString name() const override { return QStringLiteral("Web of Science"); }
    QString host() const override { return QStringLiteral("webofscience.com"); }
    Filters filters() const override { return Filters(Types) | Years | University | MostCited; }
    QStringList types() const override
    {
        return {QStringLiteral("article"), QStringLiteral("review"), QStringLiteral("book"),
                QStringLiteral("book-chapter"), QStringLiteral("conference-paper")};
    }
    bool ready(const SearchKeys &keys) const override { return !keys.webOfScienceKey.isEmpty(); }
    int intervalMs(const SearchKeys &) const override { return 1050; } // пробният план: 1 заявка в секунда

    std::optional<Page> search(const SearchQuery &query, const SearchKeys &keys, const Fetch &fetch,
                               SourceError *error) const override;

private:
    QString queryText(const SearchQuery &query) const;
    static FoundWork parse(const QJsonObject &hit);

    QUrl m_baseUrl;
    QString m_university;
};

const QHash<QString, QString> &typeNames()
{
    static const QHash<QString, QString> names{
        {QStringLiteral("article"), QStringLiteral("Article")},
        {QStringLiteral("review"), QStringLiteral("Review")},
        {QStringLiteral("book"), QStringLiteral("Book")},
        {QStringLiteral("book-chapter"), QStringLiteral("Book Chapter")},
        {QStringLiteral("conference-paper"), QStringLiteral("Proceedings Paper")},
    };
    return names;
}

// Всяка дума се търси в темата (TS: заглавие, резюме, ключови думи) ИЛИ сред
// авторите (AU). Така "petrov brucellosis" намира статия на Петров за бруцелоза.
QString inTopicOrAuthor(const QString &text)
{
    static const QRegularExpression name(QStringLiteral("^[\\p{L}' -]+$"), QRegularExpression::UseUnicodePropertiesOption);
    const QString topic = QStringLiteral("TS=(%1)").arg(text);
    QString plain = text;
    plain.remove(QLatin1Char('"'));
    return name.match(plain).hasMatch() ? QStringLiteral("(%1 OR AU=(%2))").arg(topic, text) : topic;
}

QString WebOfScienceSource::queryText(const SearchQuery &query) const
{
    QStringList parts;
    if (!query.doi.isEmpty()) {
        parts << QStringLiteral("DO=(\"%1\")").arg(query.doi);
    } else {
        SearchSyntax syntax;
        syntax.words = QStringLiteral(" AND ");
        syntax.word = [](const QString &w) {
            // near и same са оператори; в кавички са обикновени думи.
            const QString lower = w.toLower();
            const bool quote = isSymbolWord(w) || lower == QLatin1String("near") || lower == QLatin1String("same");
            return inTopicOrAuthor(quote ? QLatin1Char('"') + w + QLatin1Char('"') : w);
        };
        syntax.phrase = [](const QString &p) { return inTopicOrAuthor(QLatin1Char('"') + p + QLatin1Char('"')); };
        parts << QLatin1Char('(') + writeSearch(*query.words, syntax) + QLatin1Char(')');
    }

    QStringList names;
    for (const QString &t : query.types)
        if (const QString n = typeNames().value(t); !n.isEmpty())
            names << QLatin1Char('"') + n + QLatin1Char('"');
    if (!names.isEmpty())
        parts << QStringLiteral("DT=(%1)").arg(names.join(QStringLiteral(" OR ")));
    if (query.yearFrom || query.yearTo) // периодът е винаги с начало и край
        parts << QStringLiteral("PY=(%1-%2)")
                     .arg(query.yearFrom ? query.yearFrom : 1900)
                     .arg(query.yearTo ? query.yearTo : QDate::currentDate().year() + 1);
    if (query.universityOnly)
        parts << QStringLiteral("OG=(%1*)").arg(m_university);
    return parts.join(QStringLiteral(" AND "));
}

FoundWork WebOfScienceSource::parse(const QJsonObject &hit)
{
    FoundWork w;
    w.id = hit.value(QStringLiteral("uid")).toString();
    w.title = hit.value(QStringLiteral("title")).toString();
    const QJsonArray authors = hit.value(QStringLiteral("names")).toObject().value(QStringLiteral("authors")).toArray();
    for (const QJsonValue &a : authors)
        w.authors << a.toObject().value(QStringLiteral("displayName")).toString();
    const QJsonObject source = hit.value(QStringLiteral("source")).toObject();
    w.venue = source.value(QStringLiteral("sourceTitle")).toString();
    w.year = source.value(QStringLiteral("publishYear")).toInt();
    for (const QJsonValue &t : hit.value(QStringLiteral("types")).toArray())
        if (w.type.isEmpty())
            w.type = typeNames().key(t.toString());
    w.doi = hit.value(QStringLiteral("identifiers")).toObject().value(QStringLiteral("doi")).toString();
    // Броят е за всяка колекция отделно - взимаме основната (WOS).
    for (const QJsonValue &c : hit.value(QStringLiteral("citations")).toArray())
        if (c.toObject().value(QStringLiteral("db")).toString() == QLatin1String("WOS"))
            w.citedBy = c.toObject().value(QStringLiteral("count")).toInt();
    w.url = hit.value(QStringLiteral("links")).toObject().value(QStringLiteral("record")).toString();
    return w;
}

std::optional<LiteratureSource::Page> WebOfScienceSource::search(const SearchQuery &query, const SearchKeys &keys,
                                                                 const Fetch &fetch, SourceError *error) const
{
    Request request;
    request.url = m_baseUrl;
    request.url.setPath(m_baseUrl.path() + QStringLiteral("/documents"));
    QUrlQuery q;
    addParam(q, "q", queryText(query));
    addParam(q, "db", QStringLiteral("WOS"));
    addParam(q, "limit", QString::number(SearchQuery::PageSize));
    addParam(q, "page", QString::number(query.page));
    addParam(q, "sortField", query.sort == QLatin1String("newest")  ? QStringLiteral("PY+D")
                             : query.sort == QLatin1String("cited") ? QStringLiteral("TC+D")
                                                                    : QStringLiteral("RS+D"));
    request.url.setQuery(q);
    request.headers = {{"X-ApiKey", keys.webOfScienceKey.toLatin1()}, {"Accept", "application/json"}};

    const HttpFetcher::Result r = fetch(request);
    if (r.status == 401 || r.status == 403)
        return fail(error, "key", QStringLiteral("Web of Science не приема ключа на библиотеката."));
    if (!r.ok())
        return failHttp(error, name(), r);
    const QJsonObject found = QJsonDocument::fromJson(r.body).object();
    if (!found.contains(QStringLiteral("hits")))
        return failHttp(error, name(), {});

    Page page;
    page.total = found.value(QStringLiteral("metadata")).toObject().value(QStringLiteral("total")).toDouble();
    for (const QJsonValue &v : found.value(QStringLiteral("hits")).toArray())
        page.results.append(parse(v.toObject()).toJson());
    return page;
}

} // namespace

std::unique_ptr<LiteratureSource> makeWebOfScienceSource(const QUrl &baseUrl, const QString &university)
{
    return std::make_unique<WebOfScienceSource>(baseUrl, university);
}
