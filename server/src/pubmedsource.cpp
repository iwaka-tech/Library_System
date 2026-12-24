// PubMed (медицина, биология, ветеринарна медицина) през E-utilities на
// Националната медицинска библиотека на САЩ.
// https://www.ncbi.nlm.nih.gov/books/NBK25501/
//
// Достъп: за всеки, без ключ и без абонамент - до 3 заявки в секунда
// (с безплатен ключ - 10).
//
// Търсенето е на две стъпки: esearch връща само номерата на намереното, а
// efetch - описанията им (XML) с една обща заявка за цялата страница.

#include "literaturesource.h"

#include <QDomDocument>
#include <QHash>
#include <QJsonDocument>
#include <QRegularExpression>

namespace {

class PubMedSource : public LiteratureSource
{
public:
    PubMedSource(QUrl baseUrl, QString university)
        : m_baseUrl(std::move(baseUrl))
        , m_university(std::move(university))
    {
    }

    QString key() const override { return QStringLiteral("pubmed"); }
    QString name() const override { return QStringLiteral("PubMed"); }
    QString host() const override { return QStringLiteral("pubmed.ncbi.nlm.nih.gov"); }
    Filters filters() const override { return Filters(Types) | Years | Languages | OpenAccess | University; }
    QStringList types() const override
    {
        return {QStringLiteral("article"),  QStringLiteral("review"), QStringLiteral("book"),
                QStringLiteral("preprint"), QStringLiteral("report"), QStringLiteral("dataset")};
    }
    bool ready(const SearchKeys &) const override { return true; }
    int intervalMs(const SearchKeys &keys) const override { return keys.pubMedKey.isEmpty() ? 350 : 110; }

    std::optional<Page> search(const SearchQuery &query, const SearchKeys &keys, const Fetch &fetch,
                               SourceError *error) const override;

private:
    QString queryText(const SearchQuery &query) const;
    Request request(const char *program, const SearchKeys &keys, QUrlQuery q) const;
    static FoundWork parse(const QDomElement &entry);

    QUrl m_baseUrl;
    QString m_university;
};

QString PubMedSource::queryText(const SearchQuery &query) const
{
    QStringList parts;
    parts << (query.doi.isEmpty() ? QLatin1Char('(') + writeSearch(*query.words) + QLatin1Char(')')
                                  : QStringLiteral("\"%1\"[doi]").arg(query.doi));

    static const QHash<QString, QString> typeFilters{
        // Обзорите в PubMed са едновременно и "journal article", и "review".
        {QStringLiteral("article"), QStringLiteral("(journal article[pt] NOT review[pt])")},
        {QStringLiteral("review"), QStringLiteral("review[pt]")},
        {QStringLiteral("book"), QStringLiteral("booksdocs[filter]")},
        {QStringLiteral("preprint"), QStringLiteral("preprint[pt]")},
        {QStringLiteral("report"), QStringLiteral("technical report[pt]")},
        {QStringLiteral("dataset"), QStringLiteral("dataset[pt]")},
    };
    QStringList types;
    for (const QString &t : query.types)
        if (const QString f = typeFilters.value(t); !f.isEmpty())
            types << f;
    if (!types.isEmpty())
        parts << QLatin1Char('(') + types.join(QStringLiteral(" OR ")) + QLatin1Char(')');

    static const QHash<QString, QString> languageNames{
        {QStringLiteral("bg"), QStringLiteral("bulgarian[la]")}, {QStringLiteral("en"), QStringLiteral("english[la]")},
        {QStringLiteral("ru"), QStringLiteral("russian[la]")},   {QStringLiteral("de"), QStringLiteral("german[la]")},
        {QStringLiteral("fr"), QStringLiteral("french[la]")},    {QStringLiteral("es"), QStringLiteral("spanish[la]")},
    };
    QStringList languages;
    for (const QString &l : query.languages)
        if (const QString name = languageNames.value(l); !name.isEmpty())
            languages << name;
    if (!languages.isEmpty())
        parts << QLatin1Char('(') + languages.join(QStringLiteral(" OR ")) + QLatin1Char(')');

    if (query.yearFrom || query.yearTo) // 1000 и 3000 значат "без граница"
        parts << QStringLiteral("%1:%2[dp]").arg(query.yearFrom ? query.yearFrom : 1000).arg(query.yearTo ? query.yearTo : 3000);
    if (query.openAccessOnly)
        parts << QStringLiteral("free full text[sb]");
    if (query.universityOnly)
        parts << QStringLiteral("\"%1\"[ad]").arg(m_university);
    return parts.join(QStringLiteral(" AND "));
}

LiteratureSource::Request PubMedSource::request(const char *program, const SearchKeys &keys, QUrlQuery q) const
{
    Request r;
    r.url = m_baseUrl;
    r.url.setPath(m_baseUrl.path() + QLatin1Char('/') + QLatin1String(program));
    addParam(q, "db", QStringLiteral("pubmed"));
    if (!keys.pubMedKey.isEmpty())
        addParam(q, "api_key", keys.pubMedKey);
    r.url.setQuery(q);
    return r;
}

// Слиза по дадения път от елементи: child(e, {"Journal", "Title"}).
QDomElement child(QDomElement e, std::initializer_list<const char *> path)
{
    for (const char *name : path)
        e = e.firstChildElement(QLatin1String(name));
    return e;
}

// Всички подчинени елементи с това име.
QList<QDomElement> children(const QDomElement &parent, const char *name)
{
    QList<QDomElement> list;
    for (QDomElement e = parent.firstChildElement(QLatin1String(name)); !e.isNull(); e = e.nextSiblingElement(QLatin1String(name)))
        list << e;
    return list;
}

FoundWork PubMedSource::parse(const QDomElement &entry)
{
    // Статиите и книгите са описани малко различно.
    const bool isBook = entry.tagName() == QLatin1String("PubmedBookArticle");
    const QDomElement main = child(entry, {isBook ? "BookDocument" : "MedlineCitation"});
    const QDomElement article = isBook ? main : child(main, {"Article"});
    const QDomElement date = isBook ? child(main, {"Book", "PubDate"}) : child(article, {"Journal", "JournalIssue", "PubDate"});

    FoundWork w;
    w.id = child(main, {"PMID"}).text();
    w.url = QStringLiteral("https://pubmed.ncbi.nlm.nih.gov/%1/").arg(w.id);
    // text() събира и текста от вложени елементи (<i>, <sub>).
    w.title = child(article, {"ArticleTitle"}).text();
    if (w.title.isEmpty())
        w.title = child(main, {"Book", "BookTitle"}).text();
    w.venue = isBook ? child(main, {"Book", "BookTitle"}).text() : child(article, {"Journal", "Title"}).text();
    // <Year>2018</Year> или <MedlineDate>2018 Nov-Dec</MedlineDate>
    static const QRegularExpression fourDigits(QStringLiteral("\\d{4}"));
    w.year = fourDigits.match(date.text()).captured().toInt();

    for (const QDomElement &a : children(child(article, {"AuthorList"}), "Author")) {
        const QString person = (child(a, {"ForeName"}).text() + QLatin1Char(' ') + child(a, {"LastName"}).text()).trimmed();
        const QString name = person.isEmpty() ? child(a, {"CollectiveName"}).text() : person; // или организация
        if (!name.isEmpty())
            w.authors << name;
    }

    QStringList kinds;
    for (const QDomElement &t : children(isBook ? main : child(article, {"PublicationTypeList"}), "PublicationType"))
        kinds << t.text();
    if (isBook)
        w.type = QStringLiteral("book");
    else if (kinds.contains(QStringLiteral("Preprint")))
        w.type = QStringLiteral("preprint");
    else if (kinds.contains(QStringLiteral("Review")) || kinds.contains(QStringLiteral("Systematic Review")))
        w.type = QStringLiteral("review");
    else if (kinds.contains(QStringLiteral("Dataset")))
        w.type = QStringLiteral("dataset");
    else if (kinds.contains(QStringLiteral("Technical Report")))
        w.type = QStringLiteral("report");
    else if (kinds.contains(QStringLiteral("Journal Article")))
        w.type = QStringLiteral("article");

    // Резюмето често е на части с надпис: BACKGROUND, METHODS...
    QStringList paragraphs;
    for (const QDomElement &p : children(child(article, {"Abstract"}), "AbstractText")) {
        const QString label = p.attribute(QStringLiteral("Label"));
        paragraphs << (label.isEmpty() ? p.text() : label + QStringLiteral(": ") + p.text());
    }
    w.abstract = paragraphs.join(QLatin1Char(' '));

    // Номерата на статията. Точно тук, а не навсякъде: списъкът с цитирана
    // литература има същите елементи, но за чужди статии.
    const QDomElement ids = child(entry, {isBook ? "PubmedBookData" : "PubmedData", "ArticleIdList"});
    for (const QDomElement &id : children(ids, "ArticleId")) {
        const QString type = id.attribute(QStringLiteral("IdType"));
        if (type == QLatin1String("doi")) {
            w.doi = id.text();
        } else if (type == QLatin1String("pmc")) { // свободен пълен текст в PubMed Central
            w.openAccess = true;
            w.fullTextUrl = QStringLiteral("https://pmc.ncbi.nlm.nih.gov/articles/%1/").arg(id.text());
        }
    }
    return w;
}

std::optional<LiteratureSource::Page> PubMedSource::search(const SearchQuery &query, const SearchKeys &keys,
                                                           const Fetch &fetch, SourceError *error) const
{
    if (const QString word = query.words ? findSymbolWord(*query.words) : QString(); !word.isEmpty())
        return fail(error, "query", QStringLiteral("PubMed не различава „%1“ от „%2“.").arg(word, word.left(1)));

    // 1. Номерата на намереното.
    QUrlQuery q;
    addParam(q, "retmode", QStringLiteral("json"));
    addParam(q, "retstart", QString::number((query.page - 1) * SearchQuery::PageSize));
    addParam(q, "retmax", QString::number(SearchQuery::PageSize));
    addParam(q, "sort", query.sort == QLatin1String("newest") ? QStringLiteral("pub_date") : QStringLiteral("relevance"));
    addParam(q, "term", queryText(query));
    HttpFetcher::Result r = fetch(request("esearch.fcgi", keys, q));
    if (!r.ok())
        return failHttp(error, name(), r);
    const QJsonObject found = QJsonDocument::fromJson(r.body).object().value(QStringLiteral("esearchresult")).toObject();
    if (!found.contains(QStringLiteral("idlist")))
        return failHttp(error, name(), {});

    Page page;
    // Непозната дума PubMed просто пропуска и търси без нея. При другите бази
    // всички думи са задължителни - затова тук приемаме, че няма резултати.
    if (!found.value(QStringLiteral("errorlist")).toObject().value(QStringLiteral("phrasesnotfound")).toArray().isEmpty())
        return page;
    page.total = found.value(QStringLiteral("count")).toString().toDouble();
    QStringList ids;
    for (const QJsonValue &v : found.value(QStringLiteral("idlist")).toArray())
        ids << v.toString();
    if (ids.isEmpty())
        return page;

    // 2. Описанията им.
    QUrlQuery details;
    addParam(details, "retmode", QStringLiteral("xml"));
    addParam(details, "rettype", QStringLiteral("abstract"));
    addParam(details, "id", ids.join(QLatin1Char(',')));
    r = fetch(request("efetch.fcgi", keys, details));
    if (!r.ok())
        return failHttp(error, name(), r);
    QDomDocument doc;
    if (!doc.setContent(r.body))
        return failHttp(error, name(), {});
    QHash<QString, QJsonObject> byId;
    for (QDomElement e = doc.documentElement().firstChildElement(); !e.isNull(); e = e.nextSiblingElement()) {
        const FoundWork w = parse(e);
        byId.insert(w.id, w.toJson());
    }
    for (const QString &id : ids) // редът на esearch е по уместност
        if (byId.contains(id))
            page.results.append(byId.value(id));
    return page;
}

} // namespace

std::unique_ptr<LiteratureSource> makePubMedSource(const QUrl &baseUrl, const QString &university)
{
    return std::make_unique<PubMedSource>(baseUrl, university);
}
