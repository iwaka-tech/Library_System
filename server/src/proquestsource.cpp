// ProQuest през ProQuest Federated Search Gateway - шлюз, направен точно за
// търсачки на библиотеки. Ръководство: "ProQuest Federated Search Gateway
// User Guide" (10.12.2024), връзка от supportcenter.clarivate.com.
//
// Достъп: няма ключ. ProQuest познава университета по мрежата, от която идва
// заявката. Ако сървърът е извън нея - с името и паролата на библиотеката.
//
// Говори SRU: библиотечен стандарт на Библиотеката на Конгреса на САЩ.
// Въпросът е на език CQL, отговорът е XML с описания във формат MARC21 -
// същият, с който библиотеките си обменят каталози: 245$a е заглавието,
// 100$a - първият автор, 773 - списанието, 520 - резюмето.

#include "literaturesource.h"

#include <QDomDocument>
#include <QRegularExpression>

namespace {

// В XML едно и също име може да значи различни неща - различава ги "именното
// пространство". QDomDocument търси точно по него.
const QString MarcNamespace = QStringLiteral("http://www.loc.gov/MARC21/slim");
const QString SruNamespace = QStringLiteral("http://www.loc.gov/zing/srw/");
const QString DiagnosticNamespace = QStringLiteral("http://www.loc.gov/zing/srw/diagnostic/");

class ProQuestSource : public LiteratureSource
{
public:
    explicit ProQuestSource(QUrl baseUrl)
        : m_baseUrl(std::move(baseUrl))
    {
    }

    QString key() const override { return QStringLiteral("proquest"); }
    QString name() const override { return QStringLiteral("ProQuest"); }
    QString host() const override { return QStringLiteral("proquest.com"); }
    // Шлюзът няма филтри за език, област и свободен достъп. За вид има само
    // "научни списания" - това е нашето "статия".
    Filters filters() const override { return Filters(Types) | Years; }
    QStringList types() const override { return {QStringLiteral("article")}; }
    bool ready(const SearchKeys &keys) const override { return keys.proQuestEnabled; }
    int intervalMs(const SearchKeys &) const override { return 250; } // няма обявен лимит - не прекаляваме

    std::optional<Page> search(const SearchQuery &query, const SearchKeys &keys, const Fetch &fetch,
                               SourceError *error) const override;

private:
    static QString queryText(const SearchQuery &query);
    static FoundWork parse(const QDomElement &record);

    QUrl m_baseUrl;
};

QString ProQuestSource::queryText(const SearchQuery &query)
{
    // cql.serverChoice = целият запис; "=" търси думите в различните им
    // форми, "adj" - точната фраза.
    const auto phrase = [](const QString &p) { return QStringLiteral("cql.serverChoice adj \"%1\"").arg(p); };
    QString text;
    if (!query.doi.isEmpty()) {
        text = phrase(query.doi);
    } else {
        SearchSyntax syntax;
        syntax.word = [](const QString &w) { return QStringLiteral("cql.serverChoice = \"%1\"").arg(w); };
        syntax.phrase = phrase;
        syntax.words = QStringLiteral(" and ");
        syntax.andOperator = QStringLiteral(" and ");
        syntax.orOperator = QStringLiteral(" or ");
        syntax.notOperator = QStringLiteral(" not ");
        text = writeSearch(*query.words, syntax);
    }
    text = QLatin1Char('(') + text + QLatin1Char(')');
    if (query.types.contains(QStringLiteral("article")))
        text += QStringLiteral(" and limitScholarlyJournals=1");
    if (query.yearFrom)
        text += QStringLiteral(" and date >= %1").arg(query.yearFrom);
    if (query.yearTo)
        text += QStringLiteral(" and date <= %1").arg(query.yearTo);
    if (query.sort == QLatin1String("newest"))
        text += QStringLiteral(" sortBy date/descending");
    return text;
}

// Видът идва като свободен текст: "Journal Article", "Dissertation/Thesis"...
QString typeFrom(const QString &text)
{
    const QString t = text.toLower();
    if (t.contains(QLatin1String("dissertation")) || t.contains(QLatin1String("thesis")))
        return QStringLiteral("dissertation");
    if (t.contains(QLatin1String("conference")))
        return QStringLiteral("conference-paper");
    if (t == QLatin1String("review") || t == QLatin1String("literature review"))
        return QStringLiteral("review");
    if (t == QLatin1String("book chapter"))
        return QStringLiteral("book-chapter");
    if (t == QLatin1String("book"))
        return QStringLiteral("book");
    if (t == QLatin1String("report"))
        return QStringLiteral("report");
    if (t.endsWith(QLatin1String("article")))
        return QStringLiteral("article");
    return {}; // новини, рецензии на книги...
}

FoundWork ProQuestSource::parse(const QDomElement &record)
{
    // Едно поле в MARC: номер (tag) + подполета с букви. Полето може да се
    // повтаря (по едно 856 за всеки формат), затова ги обхождаме подред.
    FoundWork w;
    for (QDomElement field = record.firstChildElement(); !field.isNull(); field = field.nextSiblingElement()) {
        const QString tag = field.attribute(QStringLiteral("tag"));
        if (tag == QLatin1String("001")) {
            w.id = field.text().trimmed();
            continue;
        }
        const auto sub = [&field](QLatin1Char code) {
            for (QDomElement s = field.firstChildElement(); !s.isNull(); s = s.nextSiblingElement())
                if (s.attribute(QStringLiteral("code")) == code)
                    return s.text().trimmed();
            return QString();
        };
        const QString a = sub(QLatin1Char('a'));
        if (tag == QLatin1String("024") && sub(QLatin1Char('2')).toLower() == QLatin1String("doi")) {
            w.doi = a;
        } else if (tag == QLatin1String("045") && !w.year) { // "d20210701"
            w.year = sub(QLatin1Char('b')).mid(1, 4).toInt();
        } else if ((tag == QLatin1String("100") || tag == QLatin1String("700")) && !a.isEmpty()) {
            w.authors << a;
        } else if (tag == QLatin1String("245")) {
            w.title = a;
        } else if (tag == QLatin1String("260")) {
            if (w.venue.isEmpty()) // издателят - докато не срещнем списание (773)
                w.venue = sub(QLatin1Char('b'));
            static const QRegularExpression fourDigits(QStringLiteral("\\b\\d{4}\\b"));
            if (!w.year)
                w.year = fourDigits.match(sub(QLatin1Char('c'))).captured().toInt();
        } else if (tag == QLatin1String("513")) {
            w.type = typeFrom(a);
        } else if (tag == QLatin1String("520") && w.abstract.isEmpty()) {
            w.abstract = a;
        } else if (tag == QLatin1String("773")) {
            const QString journal = sub(QLatin1Char('t'));
            if (!journal.isEmpty() || !a.isEmpty())
                w.venue = journal.isEmpty() ? a : journal;
        } else if (tag == QLatin1String("856")) {
            const bool fullText = sub(QLatin1Char('3')).startsWith(QLatin1String("Full Text"), Qt::CaseInsensitive);
            QString &link = fullText ? w.fullTextUrl : w.url;
            if (link.isEmpty())
                link = sub(QLatin1Char('u'));
        }
    }
    if (w.url.isEmpty())
        w.url = w.fullTextUrl;
    return w;
}

std::optional<LiteratureSource::Page> ProQuestSource::search(const SearchQuery &query, const SearchKeys &keys,
                                                             const Fetch &fetch, SourceError *error) const
{
    if (const QString word = query.words ? findSymbolWord(*query.words) : QString(); !word.isEmpty())
        return fail(error, "query", QStringLiteral("ProQuest не различава „%1“ от „%2“.").arg(word, word.left(1)));

    Request request;
    request.url = m_baseUrl;
    request.url.setPath(m_baseUrl.path() + QStringLiteral("/search/sru/all_subscribed"));
    QUrlQuery q;
    addParam(q, "operation", QStringLiteral("searchRetrieve"));
    addParam(q, "version", QStringLiteral("1.2"));
    addParam(q, "recordSchema", QStringLiteral("marcxml"));
    addParam(q, "startRecord", QString::number((query.page - 1) * SearchQuery::PageSize + 1));
    addParam(q, "maximumRecords", QString::number(SearchQuery::PageSize));
    addParam(q, "query", queryText(query));
    if (keys.proQuestUser.isEmpty()) {
        request.url.setQuery(q);
    } else {
        // Паролата отива в тялото (POST), за да не остане в нечий дневник с адреси.
        addParam(q, "x-username", keys.proQuestUser);
        addParam(q, "x-password", keys.proQuestPassword);
        request.body = q.toString(QUrl::FullyEncoded).toLatin1();
        request.headers = {{"Content-Type", "application/x-www-form-urlencoded"}};
    }

    const HttpFetcher::Result r = fetch(request);
    if (!r.ok())
        return failHttp(error, name(), r);
    QDomDocument doc;
    if (!doc.setContent(r.body, QDomDocument::ParseOption::UseNamespaceProcessing))
        return failHttp(error, name(), {});

    // Грешките идват с код 200 и описание вътре в XML.
    const QDomNodeList count = doc.elementsByTagNameNS(SruNamespace, QStringLiteral("numberOfRecords"));
    if (count.isEmpty()) {
        const QString problem =
            doc.elementsByTagNameNS(DiagnosticNamespace, QStringLiteral("message")).at(0).toElement().text();
        if (problem.contains(QLatin1String("Authentication"), Qt::CaseInsensitive))
            return fail(error, "network",
                        keys.proQuestUser.isEmpty()
                            ? QStringLiteral("ProQuest търси само от мрежата на университета.")
                            : QStringLiteral("ProQuest не приема името и паролата на библиотеката."));
        HttpFetcher::Result bad;
        bad.status = problem.isEmpty() ? 0 : 400;
        return failHttp(error, name(), bad);
    }
    Page page;
    page.total = count.at(0).toElement().text().toDouble();
    const QDomNodeList records = doc.elementsByTagNameNS(MarcNamespace, QStringLiteral("record"));
    for (int i = 0; i < records.size(); ++i)
        page.results.append(parse(records.at(i).toElement()).toJson());
    return page;
}

} // namespace

std::unique_ptr<LiteratureSource> makeProQuestSource(const QUrl &baseUrl)
{
    return std::make_unique<ProQuestSource>(baseUrl);
}
