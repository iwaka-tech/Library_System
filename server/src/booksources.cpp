#include "booksources.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QUrlQuery>

#include <algorithm>
#include <optional>

namespace {

constexpr int kTimeoutMs = 8000;
constexpr int kMinText = 80; // по-късо описание не казва нищо за книгата
constexpr int kMaxArticle = 6000;
constexpr int kMaxDescription = 3000;
constexpr int kMaxWebPage = 1500;
constexpr int kMaxWebPages = 4;

// Малки букви и цифри, разделени с по един интервал: "Clean Code: A…" ->
// "clean code a". Така две изписвания на едно заглавие са равни.
QString comparable(const QString &text)
{
    static const QRegularExpression other(QStringLiteral("[^\\p{L}\\p{N}]+"));
    return QString(text).replace(other, QStringLiteral(" ")).trimmed().toLower();
}

QString withoutTags(QString text)
{
    static const QRegularExpression tag(QStringLiteral("<[^>]*>"));
    return text.replace(tag, QStringLiteral(" ")).simplified();
}

QJsonObject toObject(const HttpFetcher::Result &r)
{
    return QJsonDocument::fromJson(r.body).object();
}

} // namespace

BookSources::BookSources(const HttpFetcher &fetcher, const SearchKeysFile &keys, Urls urls)
    : m_fetcher(fetcher)
    , m_keys(keys)
    , m_urls(std::move(urls))
    , m_cache(6 * 3600, 500)
{
}

BookSources::Wanted BookSources::wantedFrom(const Edition &book)
{
    static const QRegularExpression brackets(QStringLiteral("\\([^)]*\\)|\\[[^\\]]*\\]"));
    static const QRegularExpression subtitle(QStringLiteral("\\s*(:|\\s[-–—]\\s).*$"));
    Wanted w;
    w.title = QString(book.title).remove(brackets).remove(QLatin1Char('"')).simplified();
    const QString main = QString(w.title).remove(subtitle);
    if (main.size() >= 4)
        w.title = main;
    w.key = comparable(w.title);
    w.isbn = book.isbn;
    static const QRegularExpression cyrillic(QStringLiteral("\\p{Cyrillic}"));
    w.language = w.title.contains(cyrillic) ? QStringLiteral("bg") : QStringLiteral("en");

    // "Иван Вазов, Константин Величков (ред.)" -> "Вазов". Инициалите се
    // прескачат: и "Петров И.", и "И. Петров" дават "Петров".
    const QStringList names = comparable(QString(book.author).remove(brackets).section(QLatin1Char(','), 0, 0))
                                  .split(QLatin1Char(' '), Qt::SkipEmptyParts);
    for (auto it = names.crbegin(); it != names.crend() && w.surname.isEmpty(); ++it)
        if (it->size() >= 3)
            w.surname = *it;
    return w;
}

BookSources::Found BookSources::find(const Edition &book) const
{
    const Wanted wanted = wantedFrom(book);
    // Помни се само пълен отговор: ако някой източник е бил зает, следващият
    // опит го пита пак.
    const QString key = QStringList{wanted.key, wanted.surname, wanted.isbn, QString::number(m_keys.current().revision)}
                            .join(QLatin1Char('|'));
    Found found;
    if (const auto cached = m_cache.find(key)) {
        for (const QJsonValue &v : cached->value(QStringLiteral("texts")).toArray()) {
            const QJsonArray t = v.toArray();
            found.texts.append({t.at(0).toString(), t.at(1).toString(), t.at(2).toString()});
        }
    } else {
        found = search(wanted);
        if (found.complete) {
            QJsonArray texts;
            for (const BookText &t : std::as_const(found.texts))
                texts.append(QJsonArray{t.name, t.url, t.text});
            m_cache.insert(key, {{QStringLiteral("texts"), texts}});
        }
    }
    const QString description = withoutTags(book.description);
    if (description.size() >= kMinText)
        found.texts.prepend({QStringLiteral("Описание в каталога"), {}, description.left(kMaxDescription)});
    return found;
}

BookSources::Found BookSources::search(const Wanted &wanted) const
{
    Found found;
    if (wanted.key.isEmpty())
        return found;
    const auto broken = [&found](const HttpFetcher::Result &r, const QJsonObject &answer) {
        // Уикипедия връща претоварването като {"error":...} с код 200.
        const bool bad = !r.ok() || answer.contains(QStringLiteral("error"));
        if (bad)
            found.complete = false;
        return bad;
    };

    // 1) Търсенето - навсякъде едновременно. Без автор не можем да познаем
    //    дали статията е за книгата, затова Уикипедия не се пита.
    std::optional<HttpFetcher::Pending> articles, works;
    std::shared_ptr<HttpStream> web;
    if (!wanted.surname.isEmpty())
        articles = m_fetcher.start(
            wikipediaUrl(wanted.language,
                         {{QStringLiteral("generator"), QStringLiteral("search")},
                          {QStringLiteral("gsrlimit"), QStringLiteral("5")},
                          {QStringLiteral("gsrsearch"),
                           QStringLiteral("intitle:\"%1\" %2").arg(wanted.title, wanted.surname)},
                          {QStringLiteral("exlimit"), QStringLiteral("5")},
                          {QStringLiteral("exintro"), QStringLiteral("1")}}),
            kTimeoutMs);
    if (!wanted.surname.isEmpty() || !wanted.isbn.isEmpty()) {
        QUrl url(m_urls.openLibrary + QStringLiteral("/search.json"));
        QUrlQuery q{{QStringLiteral("limit"), QStringLiteral("5")},
                    {QStringLiteral("fields"), QStringLiteral("key,title,author_name")}};
        const auto add = [&q](const char *name, const QString &value) {
            q.addQueryItem(QLatin1String(name), QString::fromLatin1(QUrl::toPercentEncoding(value)));
        };
        if (!wanted.isbn.isEmpty()) {
            add("isbn", wanted.isbn);
        } else {
            add("title", wanted.title);
            add("author", wanted.surname);
        }
        url.setQuery(q);
        works = m_fetcher.start(url, kTimeoutMs);
    }
    if (const QString webKey = m_keys.current().webSearchKey; !webKey.isEmpty()) {
        const QString question = wanted.language == QLatin1String("bg")
                                     ? QStringLiteral("книга „%1“ %2 – за какво е, описание")
                                     : QStringLiteral("book \"%1\" %2 - summary, description");
        const QJsonObject body{{QStringLiteral("query"), question.arg(wanted.title, wanted.surname)},
                               {QStringLiteral("search_depth"), QStringLiteral("basic")}, // 1 кредит
                               {QStringLiteral("max_results"), 8}};
        web = m_fetcher.open(QUrl(m_urls.webSearch),
                             {{"Authorization", "Bearer " + webKey.toLatin1()}, {"Content-Type", "application/json"}},
                             QJsonDocument(body).toJson(QJsonDocument::Compact), kTimeoutMs);
    }

    // 2) Самата статия и самото описание - пак заедно.
    QString articleTitle;
    std::optional<HttpFetcher::Pending> article, work;
    if (articles) {
        const HttpFetcher::Result r = articles->result();
        const QJsonObject answer = toObject(r);
        if (!broken(r, answer)) {
            const auto [id, title] = pickArticle(answer, wanted);
            articleTitle = title;
            if (id)
                article = m_fetcher.start(
                    wikipediaUrl(wanted.language, {{QStringLiteral("pageids"), QString::number(id)}}), kTimeoutMs);
        }
    }
    QString workPath;
    if (works) {
        const HttpFetcher::Result r = works->result();
        const QJsonObject answer = toObject(r);
        if (!broken(r, answer)) {
            workPath = pickWork(answer, wanted);
            if (!workPath.isEmpty())
                work = m_fetcher.start(QUrl(m_urls.openLibrary + workPath + QStringLiteral(".json")), kTimeoutMs);
        }
    }

    if (article) {
        const HttpFetcher::Result r = article->result();
        const QJsonObject answer = toObject(r);
        if (!broken(r, answer)) {
            QString text = answer.value(QStringLiteral("query")).toObject().value(QStringLiteral("pages")).toArray()
                               .at(0).toObject().value(QStringLiteral("extract")).toString();
            // Накрая са бележките и връзките - те не са за книгата.
            static const QRegularExpression notes(
                QStringLiteral("^(Източници|Бележки|Външни препратки|Вижте също|References|Notes|External links|See also)\\s*$"),
                QRegularExpression::MultilineOption);
            const auto match = notes.match(text);
            if (match.hasMatch())
                text.truncate(match.capturedStart());
            text = text.simplified().left(kMaxArticle);
            if (text.size() >= kMinText)
                found.texts.append({QStringLiteral("Уикипедия"),
                                    QStringLiteral("https://%1.wikipedia.org/wiki/%2")
                                        .arg(wanted.language,
                                             QString::fromLatin1(QUrl::toPercentEncoding(
                                                 QString(articleTitle).replace(QLatin1Char(' '), QLatin1Char('_'))))),
                                    text});
        }
    }
    if (work) {
        const HttpFetcher::Result r = work->result();
        const QJsonObject answer = toObject(r);
        if (!broken(r, answer)) {
            // Описанието е или текст, или {"type":..., "value": "текст"}.
            const QJsonValue d = answer.value(QStringLiteral("description"));
            const QString text = withoutTags(d.isObject() ? d.toObject().value(QStringLiteral("value")).toString() : d.toString());
            if (text.size() >= kMinText)
                found.texts.append({QStringLiteral("Open Library"), QStringLiteral("https://openlibrary.org") + workPath,
                                    text.left(kMaxDescription)});
        }
    }
    if (web) {
        HttpFetcher::Result r;
        r.status = web->waitForStatus();
        r.body = web->readAll();
        const QJsonObject answer = toObject(r);
        if (!broken(r, answer))
            found.texts += pickPages(answer, wanted);
        else // студентът вижда другите източници, но библиотеката трябва да разбере
            qWarning("Tavily отказа търсенето (HTTP %d) - вижте [web] в server-keys.ini.", r.status);
    }
    return found;
}

QUrl BookSources::wikipediaUrl(const QString &language, const QList<QPair<QString, QString>> &parameters) const
{
    QUrl url(m_urls.wikipedia.contains(QLatin1String("%1")) ? m_urls.wikipedia.arg(language) : m_urls.wikipedia);
    QUrlQuery q{{QStringLiteral("action"), QStringLiteral("query")},
                {QStringLiteral("format"), QStringLiteral("json")},
                {QStringLiteral("formatversion"), QStringLiteral("2")},
                {QStringLiteral("prop"), QStringLiteral("extracts")},
                {QStringLiteral("explaintext"), QStringLiteral("1")},
                {QStringLiteral("exsectionformat"), QStringLiteral("plain")}};
    // toPercentEncoding: QUrlQuery сам не кодира "+" и "&" в стойностите.
    for (const auto &[name, value] : parameters)
        q.addQueryItem(name, QString::fromLatin1(QUrl::toPercentEncoding(value)));
    url.setQuery(q);
    return url;
}

QPair<qint64, QString> BookSources::pickArticle(const QJsonObject &answer, const Wanted &wanted)
{
    // Статии със същото заглавие, но за друго: "Под игото (филм, 1952)".
    static const QRegularExpression kind(QStringLiteral("\\s*\\(([^)]*)\\)$"));
    static const QRegularExpression notBook(
        QStringLiteral("филм|сериал|пиеса|опера|мюзикъл|игра|албум|песен|списание|вестник|пояснение|"
                       "film|series|opera|musical|game|album|song|journal|magazine|newspaper|disambiguation"),
        QRegularExpression::CaseInsensitiveOption);
    QPair<qint64, QString> best{0, {}};
    int bestPlace = 0;
    for (const QJsonValue &v : answer.value(QStringLiteral("query")).toObject().value(QStringLiteral("pages")).toArray()) {
        const QJsonObject page = v.toObject();
        const QString title = page.value(QStringLiteral("title")).toString();
        if (comparable(QString(title).remove(kind)) != wanted.key || kind.match(title).captured(1).contains(notBook))
            continue;
        // Уводът споменава автора: статията е за книгата, а не за темата.
        if (!comparable(page.value(QStringLiteral("extract")).toString()).contains(wanted.surname))
            continue;
        const int place = page.value(QStringLiteral("index")).toInt(); // редът на търсачката
        if (best.first == 0 || place < bestPlace) {
            best = {page.value(QStringLiteral("pageid")).toInteger(), title};
            bestPlace = place;
        }
    }
    return best;
}

QString BookSources::pickWork(const QJsonObject &answer, const Wanted &wanted)
{
    // Ключът става част от адрес - приема се само очакваният вид.
    static const QRegularExpression path(QRegularExpression::anchoredPattern(QStringLiteral("/works/OL\\d+W")));
    for (const QJsonValue &v : answer.value(QStringLiteral("docs")).toArray()) {
        const QJsonObject doc = v.toObject();
        const QString key = doc.value(QStringLiteral("key")).toString();
        if (!path.match(key).hasMatch())
            continue;
        if (!wanted.isbn.isEmpty())
            return key; // ISBN е само на тази книга
        QString authors;
        for (const QJsonValue &a : doc.value(QStringLiteral("author_name")).toArray())
            authors += a.toString() + QLatin1Char(' ');
        const QString title = comparable(doc.value(QStringLiteral("title")).toString());
        if ((title == wanted.key || title.startsWith(wanted.key + QLatin1Char(' '))) && comparable(authors).contains(wanted.surname))
            return key;
    }
    return {};
}

QList<BookText> BookSources::pickPages(const QJsonObject &answer, const Wanted &wanted)
{
    QList<BookText> pages;
    for (const QJsonValue &v : answer.value(QStringLiteral("results")).toArray()) {
        const QJsonObject page = v.toObject();
        const QUrl url(page.value(QStringLiteral("url")).toString());
        const QString text = withoutTags(page.value(QStringLiteral("content")).toString()).left(kMaxWebPage);
        const QString all = comparable(page.value(QStringLiteral("title")).toString() + QLatin1Char(' ') + text);
        // Адресът се показва на студентите като връзка.
        const bool isWeb = url.scheme() == QLatin1String("https") || url.scheme() == QLatin1String("http");
        if (!isWeb || url.host().endsWith(QLatin1String("wikipedia.org")) || text.size() < kMinText
            || !all.contains(wanted.key) || !all.contains(wanted.surname))
            continue;
        QString name = url.host();
        if (name.startsWith(QLatin1String("www.")))
            name.remove(0, 4);
        pages.append({name, QString::fromLatin1(url.toEncoded()), text});
        if (pages.size() == kMaxWebPages)
            break;
    }
    return pages;
}
