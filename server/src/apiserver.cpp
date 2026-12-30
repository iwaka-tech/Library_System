#include "apiserver.h"

#include "accessrepository.h"
#include "aiassistant.h"
#include "booksummary.h"
#include "apisessions.h"
#include "bookmarks.h"
#include "categoryrepository.h"
#include "database.h"
#include "databasesearch.h"
#include "editionrepository.h"
#include "editionsummary.h"
#include "eresourcerepository.h"
#include "googletokenverifier.h"
#include "httpfetcher.h"
#include "httpserver.h"
#include "inquiries.h"
#include "notes.h"
#include "readingstats.h"
#include "scholarsearch.h"
#include "secretkey.h"
#include "studentrepository.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QObject>
#include <QThread>
#include <QUrl>

#include <map>
#include <mutex>

namespace {

const char *kCookieName = "lib_session";
const char *kAiCookieName = "lib_ai"; // ключът на студента за ИИ (вж. aiassistant.h)

// Ключовете на анонимните въпроси, зададени от този браузър (вж. inquiries.h).
const char *kQuestionsCookieName = "lib_questions";
constexpr int kQuestionsCookieDays = 365;
constexpr int kMaxAnonymousQuestions = 30; // толкова ключа се побират в бисквитка (4 KB)
constexpr int kMaxMessagesPerDay = 20;     // към библиотеката, от един студент
constexpr int kMaxLibrarySummaries = 10;   // нови резюмета на ден за студент, с ключа на библиотеката

// --- малки помощници за JSON и HTTP ---------------------------------------

std::string toStd(const QString &s)
{
    return s.toStdString(); // UTF-8
}

QString fromStd(const std::string &s)
{
    return QString::fromStdString(s);
}

void sendJson(httplib::Response &res, int status, const QJsonValue &value)
{
    res.status = status;
    const QByteArray body = value.isArray() ? QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact)
                                            : QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact);
    res.set_content(body.toStdString(), "application/json; charset=utf-8");
}

void sendError(httplib::Response &res, int status, const QString &message, const QString &code = {})
{
    QJsonObject o{{QStringLiteral("error"), message}};
    if (!code.isEmpty())
        o.insert(QStringLiteral("code"), code);
    sendJson(res, status, o);
}

std::optional<QJsonObject> jsonBody(const httplib::Request &req)
{
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromStdString(req.body), &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject())
        return std::nullopt;
    return doc.object();
}

// Стойността на бисквитката с даденото име от заглавието "Cookie".
QString cookieValue(const httplib::Request &req, const char *name)
{
    const QStringList parts = fromStd(req.get_header_value("Cookie")).split(QLatin1Char(';'));
    for (const QString &part : parts) {
        const int eq = part.indexOf(QLatin1Char('='));
        if (eq > 0 && part.left(eq).trimmed() == QLatin1String(name))
            return part.mid(eq + 1).trimmed();
    }
    return {};
}

// Заявка от същия компютър, и то към неговия адрес. Името в Host се проверява,
// защото чужд сайт може да насочи своето име към 127.0.0.1 („DNS rebinding“):
// тогава заявката идва от браузъра на този компютър, но я праща сайтът.
bool isLocalRequest(const httplib::Request &req)
{
    const bool fromHere = req.remote_addr == "127.0.0.1" || req.remote_addr == "::1" || req.remote_addr == "::ffff:127.0.0.1";
    const QString host = QUrl(QStringLiteral("http://") + fromStd(req.get_header_value("Host"))).host();
    return fromHere && (host == QLatin1String("localhost") || host == QLatin1String("127.0.0.1") || host == QLatin1String("::1"));
}

QString mimeType(const QString &format)
{
    if (format == QLatin1String("pdf"))
        return QStringLiteral("application/pdf");
    if (format == QLatin1String("epub"))
        return QStringLiteral("application/epub+zip");
    if (format == QLatin1String("txt"))
        return QStringLiteral("text/plain; charset=utf-8");
    return QStringLiteral("application/octet-stream");
}

QJsonObject editionJson(const Edition &e, const QString &categoryName)
{
    return {
        {QStringLiteral("id"), e.id},
        {QStringLiteral("title"), e.title},
        {QStringLiteral("author"), e.author},
        {QStringLiteral("categoryId"), e.categoryId},
        {QStringLiteral("category"), categoryName},
        {QStringLiteral("year"), e.year},
        {QStringLiteral("isbn"), e.isbn},
        {QStringLiteral("publisher"), e.publisher},
        {QStringLiteral("language"), e.language},
        {QStringLiteral("description"), e.description},
        {QStringLiteral("format"), e.format},
        {QStringLiteral("formatName"), EditionFormat::displayName(e.format)},
        {QStringLiteral("size"), double(e.fileSize)},
        // Какво може да се отвори в четеца на уеб приложението.
        {QStringLiteral("readable"), e.format == QLatin1String("pdf")},
        // Отпечатък на файла: номерът на изтрита книга може да се даде на
        // друга, а по него приложението познава, че изтегленото копие е старо.
        {QStringLiteral("file"), e.sha256.left(16)},
    };
}

QJsonObject summaryJson(const EditionSummary &s, bool shared)
{
    QJsonArray sources;
    for (const SummarySource &source : s.sources)
        sources.append(QJsonObject{{QStringLiteral("name"), source.name}, {QStringLiteral("url"), source.url}});
    return {
        {QStringLiteral("text"), s.text},
        {QStringLiteral("sources"), sources},
        {QStringLiteral("model"), s.model},
        {QStringLiteral("shared"), shared}, // false = вижда го само този студент
    };
}

// Адрес, който отваря търсене директно в базата ({q} = заявката). Само за
// бази с публично описан и стабилен адрес; за другите уеб приложението
// копира заявката и отваря базата (ако не може да търси в нея на живо).
QString searchTemplateFor(const QString &resourceUrl)
{
    const QString host = QUrl(resourceUrl).host().toLower();
    if (host.endsWith(QLatin1String("sciencedirect.com")))
        return QStringLiteral("https://www.sciencedirect.com/search?qs={q}");
    if (host == QLatin1String("pubmed.ncbi.nlm.nih.gov"))
        return QStringLiteral("https://pubmed.ncbi.nlm.nih.gov/?term={q}");
    if (host == QLatin1String("scholar.google.com"))
        return QStringLiteral("https://scholar.google.com/scholar?q={q}");
    if (host == QLatin1String("link.springer.com"))
        return QStringLiteral("https://link.springer.com/search?query={q}");
    return {};
}

// Какво търси студентът: текстът и филтрите от адреса. nullopt = няма какво
// да се търси (отговорът с грешката е готов). Пропускаме само познати
// стойности, за да не може да се "инжектира" друг филтър към базите.
std::optional<SearchQuery> searchQueryFrom(const httplib::Request &req, httplib::Response &res)
{
    const auto param = [&req](const char *name) { return fromStd(req.get_param_value(name)); };
    const auto list = [&param](const char *name) { return param(name).split(QLatin1Char(','), Qt::SkipEmptyParts); };
    const QString text = param("q").simplified();
    SearchQuery query;
    if (text.size() > 200 || !query.setText(text)) {
        sendError(res, 400, QStringLiteral("Въведете какво да се търси (до 200 знака)."));
        return std::nullopt;
    }
    query.page = qBound(1, param("page").toInt(), SearchQuery::MaxPage);
    query.openAccessOnly = param("oa") == QLatin1String("1");
    query.universityOnly = param("uni") == QLatin1String("1");
    query.sort = param("sort");
    for (const QString &t : list("type"))
        if (publicationTypes().contains(t) && !query.types.contains(t))
            query.types << t;
    // Езиците, които предлага приложението (searchFilters.ts).
    static const QStringList languages{QStringLiteral("bg"), QStringLiteral("en"), QStringLiteral("ru"),
                                       QStringLiteral("de"), QStringLiteral("fr"), QStringLiteral("es")};
    for (const QString &l : list("lang"))
        if (languages.contains(l) && !query.languages.contains(l))
            query.languages << l;
    for (const QString &f : list("field")) {
        const int id = f.toInt();
        if (id >= 11 && id <= 36 && !query.fields.contains(id))
            query.fields << id;
    }
    const auto year = [&param](const char *name) {
        const int y = param(name).toInt();
        return y >= 1000 && y <= 2100 ? y : 0;
    };
    query.yearFrom = year("from");
    query.yearTo = year("to");
    if (query.yearFrom && query.yearTo && query.yearFrom > query.yearTo)
        std::swap(query.yearFrom, query.yearTo);
    return query;
}

QJsonObject noteJson(const Note &n)
{
    QJsonArray quotes;
    for (const NoteQuote &q : n.quotes)
        quotes.append(QJsonObject{{QStringLiteral("number"), q.number},
                                  {QStringLiteral("position"), q.position},
                                  {QStringLiteral("start"), q.start},
                                  {QStringLiteral("text"), q.text}});
    return {
        {QStringLiteral("id"), n.id},
        {QStringLiteral("body"), n.body},
        {QStringLiteral("createdAt"), n.createdAt},
        {QStringLiteral("updatedAt"), n.updatedAt},
        {QStringLiteral("quotes"), quotes},
    };
}

Note noteFromJson(const QJsonObject &o)
{
    Note n;
    n.body = o.value(QStringLiteral("body")).toString();
    for (const QJsonValue &v : o.value(QStringLiteral("quotes")).toArray()) {
        const QJsonObject q = v.toObject();
        n.quotes.append({q.value(QStringLiteral("number")).toInt(), q.value(QStringLiteral("position")).toVariant().toString(),
                         q.value(QStringLiteral("start")).toInt(), q.value(QStringLiteral("text")).toString()});
    }
    return n;
}

QJsonObject inquiryJson(const Inquiry &i)
{
    QJsonArray messages;
    for (const InquiryMessage &m : i.messages)
        messages.append(QJsonObject{{QStringLiteral("id"), m.id},
                                    {QStringLiteral("fromLibrary"), m.fromLibrary},
                                    {QStringLiteral("text"), m.text},
                                    {QStringLiteral("date"), m.date.toString(Qt::ISODate)}});
    return {
        {QStringLiteral("id"), i.id},
        {QStringLiteral("anonymous"), i.anonymous},
        {QStringLiteral("about"), i.about},
        {QStringLiteral("waiting"), i.waiting},
        {QStringLiteral("unread"), i.unread},
        {QStringLiteral("messages"), messages},
    };
}

QJsonObject fieldJson(const StudentField &f)
{
    return {
        {QStringLiteral("id"), f.id},
        {QStringLiteral("label"), f.label},
        {QStringLiteral("kind"), f.kind},
        {QStringLiteral("options"), QJsonArray::fromStringList(f.options)},
        {QStringLiteral("required"), f.required},
    };
}

} // namespace

// --- вътрешността на сървъра ----------------------------------------------

// Колко пъти днес - за всеки студент. Без заключване (mutex): ползва се само
// от нишката на базата.
class DailyCount
{
public:
    int of(const QString &who)
    {
        startDay();
        return m_counts.value(who);
    }
    void add(const QString &who)
    {
        startDay();
        ++m_counts[who];
    }

private:
    void startDay()
    {
        if (m_day == QDate::currentDate())
            return;
        m_day = QDate::currentDate();
        m_counts.clear();
    }
    QDate m_day;
    QHash<QString, int> m_counts;
};

struct ApiServer::Impl
{
    explicit Impl(Options o)
        : options(std::move(o))
        , editions(FileStore(options.filesRoot))
        , searchKeys(options.searchKeysFile, options.openAlexKey)
        , scholar(fetcher, searchKeys, options.openAlexUrl, options.openAlexInstitution)
        , databases(fetcher, searchKeys, makeSources(options))
        , ai(fetcher, options.aiBaseUrl)
        , bookSources(fetcher, searchKeys, options.bookSources)
    {
    }

    // Базите, в които търсим на живо - в реда, в който ги вижда студентът.
    static std::vector<std::unique_ptr<LiteratureSource>> makeSources(const Options &o)
    {
        std::vector<std::unique_ptr<LiteratureSource>> list;
        list.push_back(makeScopusSource(o.scopusUrl, o.universityName));
        list.push_back(makeWebOfScienceSource(o.webOfScienceUrl, o.universityName));
        list.push_back(makeProQuestSource(o.proQuestUrl));
        list.push_back(makePubMedSource(o.pubMedUrl, o.universityName));
        return list;
    }

    Options options;
    HttpServer http;
    QThread worker;          // нишката на базата
    QObject *workerContext = nullptr;
    int port = 0;
    EditionRepository editions;
    HttpFetcher fetcher;     // мрежова нишка за Google, базите данни и ИИ
    SearchKeysFile searchKeys;
    ScholarSearch scholar;
    DatabaseSearch databases;
    AiAssistant ai;
    BookSources bookSources;

    void runInWorker(const std::function<void()> &f)
    {
        if (QThread::currentThread() == &worker) {
            f();
            return;
        }
        QMetaObject::invokeMethod(workerContext, f, Qt::BlockingQueuedConnection);
    }

    // Кой е влязъл: по бисквитката (уеб) или "Authorization: Bearer" (програми).
    std::optional<ApiUser> currentUser(const httplib::Request &req) const
    {
        QString token = cookieValue(req, kCookieName);
        const QString auth = fromStd(req.get_header_value("Authorization"));
        if (token.isEmpty() && auth.startsWith(QLatin1String("Bearer ")))
            token = auth.mid(7).trimmed();
        return ApiSessions().find(token);
    }

    // Изисквания към една заявка.
    enum Access { Public, LoggedIn, CompleteProfile };
    using Handler = std::function<void(const ApiUser &, const httplib::Request &, httplib::Response &)>;

    // Регистрира адрес. Обикновено всичко се изпълнява в нишката на базата.
    // inWorker = false: само проверката кой е влязъл е там, а самият
    // обработчик върви в нишката на заявката - за адреси, които чакат външна
    // услуга (Google, OpenAlex) и не бива да задържат базата.
    void route(const char *method, const char *pattern, Access access, Handler handler, bool inWorker = true)
    {
        auto wrapped = [this, access, handler, inWorker](const httplib::Request &req, httplib::Response &res) {
            ApiUser user;
            bool allowed = false;
            if (inWorker) {
                runInWorker([&] {
                    if (authorize(access, req, res, user))
                        handler(user, req, res);
                });
                return;
            }
            runInWorker([&] { allowed = authorize(access, req, res, user); });
            if (allowed)
                handler(user, req, res);
        };
        const std::string m = method;
        if (m == "GET")
            http.Get(pattern, wrapped);
        else if (m == "POST")
            http.Post(pattern, wrapped);
        else if (m == "PUT")
            http.Put(pattern, wrapped);
        else if (m == "DELETE")
            http.Delete(pattern, wrapped);
    }

    // Обща проверка на всяка заявка. false = отговорът (грешката) е готов.
    bool authorize(Access access, const httplib::Request &req, httplib::Response &res, ApiUser &user) const
    {
        res.set_header("Cache-Control", "no-store");
        // Защита от CSRF: заявките, които променят нещо, трябва да са JSON.
        // Чужд сайт може да изпрати формуляр към нас, но не и JSON заявка с
        // нашата бисквитка (SameSite + браузърът иска разрешение за CORS).
        if (req.method != "GET" && req.method != "HEAD"
            && fromStd(req.get_header_value("Content-Type")).section(QLatin1Char(';'), 0, 0).trimmed()
                   != QLatin1String("application/json")) {
            sendError(res, 415, QStringLiteral("Очаква се JSON (Content-Type: application/json)."));
            return false;
        }
        if (access != Public) {
            const auto found = currentUser(req);
            if (!found) {
                sendError(res, 401, QStringLiteral("Не сте влезли или сесията е изтекла."), QStringLiteral("unauthorized"));
                return false;
            }
            user = *found;
            if (access == CompleteProfile && !user.isLibrarian() && !StudentRepository().isProfileComplete(user.email)) {
                sendError(res, 403, QStringLiteral("Първо попълнете профила си."), QStringLiteral("profile_incomplete"));
                return false;
            }
        }
        return true;
    }

    // Обща част на входа: роля, запис на входа, сесия, бисквитка.
    void signIn(const QString &email, const QString &name, const httplib::Request &req, httplib::Response &res)
    {
        ApiUser user{email.trimmed().toLower(), name, QStringLiteral("student")};
        if (AccessRepository().isLibrarian(user.email))
            user.role = QStringLiteral("librarian");
        else
            StudentRepository().recordLogin(user.email, user.name, nullptr);
        QString error;
        const QString token = ApiSessions().create(user, options.sessionDays, &error);
        if (token.isEmpty()) {
            sendError(res, 500, QStringLiteral("Сесията не може да бъде създадена: %1").arg(error));
            return;
        }
        setCookie(res, kCookieName, token.toLatin1(), "/", options.sessionDays);
        // Общ компютър: ключовете на предишния студент се изтриват.
        if (!cookieValue(req, kAiCookieName).isEmpty() && !aiAccount(user, req))
            setAiCookie(res, {});
        if (!cookieValue(req, kQuestionsCookieName).isEmpty() && questionKeys(user, req).isEmpty())
            setQuestionKeys(res, user, {});
        sendJson(res, 200, meJson(user));
    }

    // Изход: на общ компютър не бива да остане нищо от студента.
    void forgetBrowser(const ApiUser &user, const httplib::Request &req, httplib::Response &res) const
    {
        ApiSessions().remove(cookieValue(req, kCookieName));
        setCookie(res, kCookieName, {}, "/", 0);
        setAiCookie(res, {});
        setQuestionKeys(res, user, {});
    }

    // HttpOnly - JavaScript не може да прочете бисквитката (защита от XSS);
    // SameSite=Strict - не се изпраща при заявки от чужди сайтове.
    // Празна стойност = бисквитката се изтрива.
    void setCookie(httplib::Response &res, const char *name, const QByteArray &value, const char *path, int days) const
    {
        QString cookie = QStringLiteral("%1=%2; Path=%3; HttpOnly; SameSite=Strict; Max-Age=%4")
                             .arg(QString::fromLatin1(name), QString::fromLatin1(value), QString::fromLatin1(path))
                             .arg(value.isEmpty() ? 0 : days * 24 * 3600);
        if (options.secureCookie)
            cookie += QStringLiteral("; Secure");
        res.set_header("Set-Cookie", toStd(cookie)); // добавя още едно заглавие, не заменя предишното
    }

    void setAiCookie(httplib::Response &res, const QByteArray &value) const
    {
        setCookie(res, kAiCookieName, value, "/api/v1", options.sessionDays);
    }

    // Ключовете на анонимните въпроси от този браузър. В бисквитката е и
    // отпечатък на имейла: на общ компютър следващият студент не бива да ги
    // вижда. Самият имейл не се записва в нея.
    QStringList questionKeys(const ApiUser &user, const httplib::Request &req) const
    {
        const QByteArray json = QByteArray::fromBase64(cookieValue(req, kQuestionsCookieName).toLatin1(),
                                                       QByteArray::Base64UrlEncoding);
        const QJsonObject o = QJsonDocument::fromJson(json).object();
        QStringList keys;
        if (o.value(QStringLiteral("u")).toString() == SecretKey::hash(user.email))
            for (const QJsonValue &key : o.value(QStringLiteral("k")).toArray())
                keys << key.toString();
        return keys.mid(0, kMaxAnonymousQuestions); // бисквитката може да е пипана
    }

    void setQuestionKeys(httplib::Response &res, const ApiUser &user, const QStringList &keys) const
    {
        const QJsonObject o{{QStringLiteral("u"), SecretKey::hash(user.email)},
                            {QStringLiteral("k"), QJsonArray::fromStringList(keys)}};
        const QByteArray value = QJsonDocument(o).toJson(QJsonDocument::Compact)
                                     .toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
        setCookie(res, kQuestionsCookieName, keys.isEmpty() ? QByteArray() : value, "/api/v1", kQuestionsCookieDays);
    }

    // Чии въпроси вижда този браузър: с името на студента + анонимните от тук.
    InquiryOwner inquiryOwner(const ApiUser &user, const httplib::Request &req) const
    {
        return {user.email, questionKeys(user, req)};
    }

    // Колко съобщения е пратил всеки днес. Само в паметта: ако броячът беше в
    // базата, по него би се познал и авторът на анонимните въпроси. Ползва се
    // само от нишката на базата, затова не му трябва заключване (mutex).
    DailyCount writtenToday;

    // false = лимитът за деня е стигнат (отговорът с грешката е готов).
    bool mayWriteToday(const ApiUser &user, httplib::Response &res)
    {
        if (writtenToday.of(user.email) < kMaxMessagesPerDay)
            return true;
        sendError(res, 429, QStringLiteral("Стигнахте лимита от %1 съобщения за днес. Продължете утре.").arg(kMaxMessagesPerDay),
                  QStringLiteral("daily_limit"));
        return false;
    }

    void sendInquiry(httplib::Response &res, const InquiryOwner &owner, int id) const
    {
        QString error;
        if (const auto list = InquiryRepository().own(owner, &error)) {
            for (const Inquiry &i : *list) {
                if (i.id == id) {
                    sendJson(res, 201, inquiryJson(i));
                    return;
                }
            }
        }
        sendError(res, 500, error);
    }

    std::optional<AiAccount> aiAccount(const ApiUser &user, const httplib::Request &req) const
    {
        return AiAssistant::fromCookie(cookieValue(req, kAiCookieName), user.email);
    }

    // Състоянието за уеб приложението. Самият ключ никога не се връща.
    QJsonObject aiJson(bool connected) const
    {
        return {{QStringLiteral("connected"), connected}, {QStringLiteral("loginUrl"), ai.loginUrl()}};
    }

    // Грешка от OpenRouter. Ако ключът вече не важи, бисквитката се маха -
    // студентът вижда бутона за вход, а не същата грешка при всеки въпрос.
    void sendAiError(httplib::Response &res, const AiError &error) const
    {
        if (error.code == QLatin1String("ai_key"))
            setAiCookie(res, {});
        sendError(res, error.status, error.message, error.code);
    }

    QJsonObject meJson(const ApiUser &user) const
    {
        return {
            {QStringLiteral("email"), user.email},
            {QStringLiteral("name"), user.name},
            {QStringLiteral("role"), user.role},
            {QStringLiteral("profileComplete"),
             user.isLibrarian() || StudentRepository().isProfileComplete(user.email)},
        };
    }

    // Резюметата, които се правят в момента: на книга - по едно. Двама
    // студенти, поискали същото, се редят: вторият получава готовото.
    DailyCount librarySummaries; // с ключа на библиотеката - да стигне за всички
    std::mutex summaryMutex;
    std::map<int, std::weak_ptr<std::mutex>> summaryTurns;
    std::shared_ptr<std::mutex> summaryTurn(int editionId)
    {
        const std::lock_guard<std::mutex> lock(summaryMutex);
        std::shared_ptr<std::mutex> turn = summaryTurns[editionId].lock();
        if (!turn)
            summaryTurns[editionId] = turn = std::make_shared<std::mutex>();
        return turn;
    }

    // Пита ИИ с първия акаунт, който стане. Слаб отговор се иска още веднъж:
    // OpenRouter избира друг модел.
    BookSummary::Verdict writeSummary(const QList<AiAccount> &accounts, const QJsonArray &messages, EditionSummary *summary,
                                      AiError *error) const
    {
        for (const AiAccount &account : accounts) {
            for (int attempt = 0; attempt < 2; ++attempt) {
                const auto answer = ai.answer(account, messages, &summary->model, error);
                if (!answer)
                    break;
                const auto verdict = BookSummary::check(*answer, &summary->text);
                if (verdict != BookSummary::Verdict::Bad)
                    return verdict;
                *error = {502, QStringLiteral("ИИ не успя да напише добро резюме. Опитайте пак."), {}};
            }
        }
        return BookSummary::Verdict::Bad;
    }

    std::optional<Edition> editionFromPath(const httplib::Request &req, httplib::Response &res) const
    {
        const auto e = editions.findById(fromStd(req.matches[1]).toInt());
        if (!e)
            sendError(res, 404, QStringLiteral("Няма такова издание."));
        return e;
    }

    QString categoryName(int id) const
    {
        for (const Category &c : CategoryRepository().all())
            if (c.id == id)
                return c.name;
        return {};
    }

    void registerRoutes();
    void registerInquiries();
    void registerAi();
    void registerSummaries();
    void registerWebApp();
};

void ApiServer::Impl::registerRoutes()
{
    route("GET", "/api/v1/health", Public, [](const ApiUser &, const httplib::Request &, httplib::Response &res) {
        sendJson(res, 200, QJsonObject{{QStringLiteral("status"), QStringLiteral("ok")}});
    });

    // --- вход -------------------------------------------------------------
    route("GET", "/api/v1/auth/config", Public, [this](const ApiUser &, const httplib::Request &, httplib::Response &res) {
        sendJson(res, 200, QJsonObject{{QStringLiteral("googleClientId"), options.googleClientId},
                                       {QStringLiteral("domain"), options.domain},
                                       {QStringLiteral("devLogin"), options.devLogin},
                                       // Приложението показва голям надпис, за да не
                                       // се обърка пробният сървър с истинския.
                                       {QStringLiteral("fakeAi"), !options.aiBaseUrl.isEmpty()}});
    });

    route("POST", "/api/v1/auth/google", Public, [this](const ApiUser &, const httplib::Request &req, httplib::Response &res) {
        const auto body = jsonBody(req);
        const QByteArray credential = body ? body->value(QStringLiteral("credential")).toString().toLatin1() : QByteArray();
        QString error;
        // Чакането на Google е извън нишката на базата (inWorker = false).
        const auto user = GoogleTokenVerifier(fetcher, options.googleClientId, options.domain, options.tokenInfoUrl)
                              .verify(credential, &error);
        if (!user) {
            sendError(res, 401, error);
            return;
        }
        runInWorker([&] { signIn(user->email, user->name, req, res); });
    }, false);

    // Вход без Google - само за разработка (--dev) и само от същия компютър.
    route("POST", "/api/v1/auth/dev", Public, [this](const ApiUser &, const httplib::Request &req, httplib::Response &res) {
        if (!options.devLogin || !isLocalRequest(req)) {
            sendError(res, 404, QStringLiteral("Няма такъв адрес."));
            return;
        }
        const auto body = jsonBody(req);
        const QString email = body ? body->value(QStringLiteral("email")).toString().trimmed().toLower() : QString();
        if (!AccessRepository::isDomainEmail(email, options.domain)) {
            sendError(res, 403, QStringLiteral("Само акаунти @%1.").arg(options.domain));
            return;
        }
        signIn(email, body->value(QStringLiteral("name")).toString().trimmed().left(100), req, res);
    });

    route("POST", "/api/v1/auth/logout", LoggedIn, [this](const ApiUser &user, const httplib::Request &req, httplib::Response &res) {
        forgetBrowser(user, req, res);
        sendJson(res, 200, QJsonObject{});
    });

    // --- профил -----------------------------------------------------------
    route("GET", "/api/v1/me", LoggedIn, [this](const ApiUser &user, const httplib::Request &, httplib::Response &res) {
        sendJson(res, 200, meJson(user));
    });

    route("GET", "/api/v1/profile-fields", LoggedIn, [](const ApiUser &, const httplib::Request &, httplib::Response &res) {
        QJsonArray fields;
        for (const StudentField &f : StudentRepository().fields())
            fields.append(fieldJson(f));
        sendJson(res, 200, fields);
    });

    route("GET", "/api/v1/me/profile", LoggedIn, [](const ApiUser &user, const httplib::Request &, httplib::Response &res) {
        QJsonObject values;
        if (const auto s = StudentRepository().student(user.email))
            for (auto it = s->values.constBegin(); it != s->values.constEnd(); ++it)
                values.insert(QString::number(it.key()), it.value());
        sendJson(res, 200, QJsonObject{{QStringLiteral("values"), values}});
    });

    route("PUT", "/api/v1/me/profile", LoggedIn, [this](const ApiUser &user, const httplib::Request &req, httplib::Response &res) {
        if (user.isLibrarian()) {
            sendError(res, 403, QStringLiteral("Профилът е само за студенти."));
            return;
        }
        const auto body = jsonBody(req);
        QHash<int, QString> values;
        const QJsonObject in = body ? body->value(QStringLiteral("values")).toObject() : QJsonObject();
        for (auto it = in.constBegin(); it != in.constEnd(); ++it)
            values.insert(it.key().toInt(), it.value().toString().trimmed());
        QString error;
        // Същите проверки като в настолната програма (StudentRepository).
        if (!StudentRepository().saveProfile(user.email, values, &error)) {
            sendError(res, 422, error);
            return;
        }
        sendJson(res, 200, meJson(user));
    });

    route("DELETE", "/api/v1/me", LoggedIn, [this](const ApiUser &user, const httplib::Request &req, httplib::Response &res) {
        // Право на изтриване: профилът, прогресът, отметките, бележките и
        // въпросите с име изчезват (CASCADE). Сесиите четене остават - те не
        // сочат към никого. Анонимните въпроси също: познаваме ги само по
        // ключовете в браузъра му, затова се трият сега, докато ги има.
        const InquiryOwner owner = inquiryOwner(user, req);
        if (const auto inquiries = InquiryRepository().own(owner, nullptr))
            for (const Inquiry &i : *inquiries)
                InquiryRepository().removeOwn(owner, i.id, nullptr);
        StudentRepository().removeStudent(user.email, nullptr);
        forgetBrowser(user, req, res);
        sendJson(res, 200, QJsonObject{});
    });

    // --- каталог ----------------------------------------------------------
    route("GET", "/api/v1/categories", CompleteProfile, [](const ApiUser &, const httplib::Request &, httplib::Response &res) {
        QJsonArray list;
        for (const Category &c : CategoryRepository().all())
            list.append(QJsonObject{{QStringLiteral("id"), c.id}, {QStringLiteral("name"), c.name}});
        sendJson(res, 200, list);
    });

    route("GET", "/api/v1/editions", CompleteProfile, [this](const ApiUser &, const httplib::Request &req, httplib::Response &res) {
        EditionFilter filter;
        filter.text = fromStd(req.get_param_value("q")).left(200);
        filter.categoryId = fromStd(req.get_param_value("category")).toInt();
        filter.format = fromStd(req.get_param_value("format")).left(10);
        // Година от/до - за общото търсене (изданията без година отпадат,
        // когато е зададен период).
        const int yearFrom = fromStd(req.get_param_value("from")).toInt();
        const int yearTo = fromStd(req.get_param_value("to")).toInt();
        QJsonArray list;
        for (const EditionListItem &item : editions.search(filter)) {
            const int y = item.edition.year;
            if ((yearFrom && (y == 0 || y < yearFrom)) || (yearTo && (y == 0 || y > yearTo)))
                continue;
            list.append(editionJson(item.edition, item.categoryName));
        }
        sendJson(res, 200, list);
    });

    route("GET", R"(/api/v1/editions/(\d+))", CompleteProfile, [this](const ApiUser &user, const httplib::Request &req, httplib::Response &res) {
        const auto e = editionFromPath(req, res);
        if (!e)
            return;
        QJsonObject o = editionJson(*e, categoryName(e->categoryId));
        o.insert(QStringLiteral("progress"), ReadingStats().progress(user.email, e->id));
        sendJson(res, 200, o);
    });

    // Самият файл. httplib сам обслужва "Range" (части от файла) - четецът
    // на PDF зарежда само страниците, които се гледат.
    route("GET", R"(/api/v1/editions/(\d+)/content)", CompleteProfile, [this](const ApiUser &, const httplib::Request &req, httplib::Response &res) {
        const auto e = editionFromPath(req, res);
        if (!e)
            return;
        const QString path = editions.filePath(*e);
        if (!QFileInfo::exists(path)) {
            sendError(res, 404, QStringLiteral("Файлът на изданието липсва на сървъра."));
            return;
        }
        res.set_header("Content-Disposition",
                       toStd(QStringLiteral("inline; filename*=UTF-8''%1")
                                 .arg(QString::fromLatin1(QUrl::toPercentEncoding(e->fileName)))));
        res.set_header("Cache-Control", "private, max-age=3600");
        res.set_file_content(toStd(QDir::toNativeSeparators(path)), toStd(mimeType(e->format)));
    });

    route("GET", R"(/api/v1/editions/(\d+)/progress)", CompleteProfile, [this](const ApiUser &user, const httplib::Request &req, httplib::Response &res) {
        const auto e = editionFromPath(req, res);
        if (e)
            sendJson(res, 200, QJsonObject{{QStringLiteral("position"), ReadingStats().progress(user.email, e->id)}});
    });

    route("PUT", R"(/api/v1/editions/(\d+)/progress)", CompleteProfile, [this](const ApiUser &user, const httplib::Request &req, httplib::Response &res) {
        const auto e = editionFromPath(req, res);
        if (!e)
            return;
        const auto body = jsonBody(req);
        QString error;
        if (!ReadingStats().saveProgress(user.email, e->id,
                                         body ? body->value(QStringLiteral("position")).toVariant().toString() : QString(),
                                         &error)) {
            sendError(res, 422, error);
            return;
        }
        sendJson(res, 200, QJsonObject{});
    });

    // --- отметки ------------------------------------------------------------
    // Всеки вижда и променя само своите: имейлът идва от сесията, никога от
    // заявката. Библиотекарите нямат студентски запис, затова и отметки.
    route("GET", R"(/api/v1/editions/(\d+)/bookmarks)", CompleteProfile, [this](const ApiUser &user, const httplib::Request &req, httplib::Response &res) {
        const auto e = editionFromPath(req, res);
        if (!e)
            return;
        QString error;
        const auto bookmarks = BookmarkRepository().all(user.email, e->id, &error);
        if (!bookmarks) {
            sendError(res, 500, error);
            return;
        }
        QJsonArray list;
        for (const Bookmark &b : *bookmarks)
            list.append(QJsonObject{{QStringLiteral("position"), b.position},
                                    {QStringLiteral("note"), b.note},
                                    {QStringLiteral("createdAt"), b.createdAt}});
        sendJson(res, 200, list);
    });

    // PUT добавя отметка или сменя бележката ѝ; DELETE я маха.
    const auto changeBookmark = [this](const ApiUser &user, const httplib::Request &req, httplib::Response &res) {
        const auto e = editionFromPath(req, res);
        if (!e)
            return;
        if (user.isLibrarian()) {
            sendError(res, 403, QStringLiteral("Отметките са само за студенти."));
            return;
        }
        const QJsonObject body = jsonBody(req).value_or(QJsonObject());
        const QString position = body.value(QStringLiteral("position")).toVariant().toString();
        QString error;
        const bool ok = req.method == "PUT"
                            ? BookmarkRepository().save(user.email, e->id, position,
                                                        body.value(QStringLiteral("note")).toString(), &error)
                            : BookmarkRepository().remove(user.email, e->id, position, &error);
        if (!ok) {
            sendError(res, 422, error);
            return;
        }
        sendJson(res, 200, QJsonObject{});
    };
    route("PUT", R"(/api/v1/editions/(\d+)/bookmarks)", CompleteProfile, changeBookmark);
    route("DELETE", R"(/api/v1/editions/(\d+)/bookmarks)", CompleteProfile, changeBookmark);

    // --- бележки с цитати ---------------------------------------------------
    route("GET", R"(/api/v1/editions/(\d+)/notes)", CompleteProfile, [this](const ApiUser &user, const httplib::Request &req, httplib::Response &res) {
        const auto e = editionFromPath(req, res);
        if (!e)
            return;
        QString error;
        const auto notes = NoteRepository().all(user.email, e->id, &error);
        if (!notes) {
            sendError(res, 500, error);
            return;
        }
        QJsonArray list;
        for (const Note &n : *notes)
            list.append(noteJson(n));
        sendJson(res, 200, list);
    });

    route("POST", R"(/api/v1/editions/(\d+)/notes)", CompleteProfile, [this](const ApiUser &user, const httplib::Request &req, httplib::Response &res) {
        const auto e = editionFromPath(req, res);
        if (!e)
            return;
        if (user.isLibrarian()) {
            sendError(res, 403, QStringLiteral("Бележките са само за студенти."));
            return;
        }
        Note note = noteFromJson(jsonBody(req).value_or(QJsonObject()));
        QString error;
        if (!NoteRepository().insert(user.email, e->id, note, &error)) {
            sendError(res, 422, error);
            return;
        }
        sendJson(res, 201, noteJson(NoteRepository().find(user.email, note.id).value_or(note)));
    });

    // PUT заменя цялата бележка (текст + цитати), затова повторена заявка
    // не добавя нищо два пъти.
    route("PUT", R"(/api/v1/notes/(\d+))", CompleteProfile, [](const ApiUser &user, const httplib::Request &req, httplib::Response &res) {
        Note note = noteFromJson(jsonBody(req).value_or(QJsonObject()));
        note.id = fromStd(req.matches[1]).toInt();
        QString error;
        if (!NoteRepository().update(user.email, note, &error)) {
            // Чужда бележка изглежда точно като несъществуваща.
            if (error.isEmpty())
                sendError(res, 404, QStringLiteral("Няма такава бележка."));
            else
                sendError(res, 422, error);
            return;
        }
        sendJson(res, 200, noteJson(NoteRepository().find(user.email, note.id).value_or(note)));
    });

    route("DELETE", R"(/api/v1/notes/(\d+))", CompleteProfile, [](const ApiUser &user, const httplib::Request &req, httplib::Response &res) {
        QString error;
        if (!NoteRepository().remove(user.email, fromStd(req.matches[1]).toInt(), &error)) {
            sendError(res, 500, error);
            return;
        }
        sendJson(res, 200, QJsonObject{});
    });

    registerInquiries();
    registerAi();
    registerSummaries();

    // Сесия четене от уеб приложението -> таб "Статистика" при библиотекаря.
    route("POST", "/api/v1/reading-sessions", CompleteProfile, [](const ApiUser &user, const httplib::Request &req, httplib::Response &res) {
        if (user.isLibrarian()) { // четенето на библиотекарите не е студентска статистика
            sendJson(res, 200, QJsonObject{{QStringLiteral("duplicate"), false}});
            return;
        }
        const auto body = jsonBody(req);
        if (!body) {
            sendError(res, 400, QStringLiteral("Невалидни данни."));
            return;
        }
        const QDateTime started = QDateTime::fromString(body->value(QStringLiteral("startedAt")).toString(), Qt::ISODate);
        QString error;
        bool duplicate = false;
        if (!ReadingStats().recordSession(user.email, body->value(QStringLiteral("editionId")).toInt(),
                                          started.toLocalTime(), body->value(QStringLiteral("minutes")).toInt(-1),
                                          &error, body->value(QStringLiteral("clientId")).toString(), &duplicate)) {
            sendError(res, 422, error);
            return;
        }
        sendJson(res, duplicate ? 200 : 201, QJsonObject{{QStringLiteral("duplicate"), duplicate}});
    });

    route("GET", "/api/v1/resources", CompleteProfile, [this](const ApiUser &, const httplib::Request &, httplib::Response &res) {
        QJsonArray list;
        for (const EResource &r : EResourceRepository().all())
            list.append(QJsonObject{{QStringLiteral("id"), r.id},
                                    {QStringLiteral("name"), r.name},
                                    {QStringLiteral("url"), r.url},
                                    {QStringLiteral("description"), r.description},
                                    {QStringLiteral("searchUrl"), searchTemplateFor(r.url)},
                                    // Коя от базите в /search е това; празно = само връзка.
                                    {QStringLiteral("live"), databases.keyForUrl(r.url)}});
        sendJson(res, 200, list);
    });

    // В кои бази може да се търси и кои филтри спазва всяка.
    route("GET", "/api/v1/search", CompleteProfile, [this](const ApiUser &, const httplib::Request &, httplib::Response &res) {
        QJsonArray list = databases.sources();
        list.prepend(DatabaseSearch::describe(QStringLiteral("openalex"), QStringLiteral("OpenAlex"), true,
                                              LiteratureSource::AllFilters, publicationTypes()));
        sendJson(res, 200, list);
    });

    // Търсене в една база. Приложението пита всички едновременно и показва
    // всяка, щом отговори. Върви извън нишката на базата: чака интернет, а
    // каталогът трябва да остане свободен за другите.
    route("GET", R"(/api/v1/search/([a-z]+))", CompleteProfile, [this](const ApiUser &, const httplib::Request &req, httplib::Response &res) {
        const auto query = searchQueryFrom(req, res);
        if (!query)
            return;
        const QString key = fromStd(req.matches[1]);
        SourceError error;
        const auto found = key == QLatin1String("openalex") ? scholar.search(*query, &error)
                                                            : databases.search(key, *query, &error);
        if (found) {
            sendJson(res, 200, *found);
            return;
        }
        // 502 = външна услуга не отговори както трябва.
        const int status = error.code == QLatin1String("unknown") ? 404
                           : error.code == QLatin1String("filters") || error.code == QLatin1String("query") ? 422
                                                                                                          : 502;
        sendError(res, status, error.message, error.code);
    }, false);
}

// „Питай библиотеката“. Библиотекарят отговаря от таб „Запитвания“ в своята
// програма, която работи направо с базата - затова тук е само студентът.
void ApiServer::Impl::registerInquiries()
{
    route("GET", "/api/v1/inquiries", CompleteProfile, [this](const ApiUser &user, const httplib::Request &req, httplib::Response &res) {
        QString error;
        const auto list = InquiryRepository().own(inquiryOwner(user, req), &error);
        if (!list) {
            sendError(res, 500, error);
            return;
        }
        QJsonArray items;
        for (const Inquiry &i : *list)
            items.append(inquiryJson(i));
        // identity = как ще се подпише въпрос с име. Студентът го вижда,
        // преди да изпрати - точно каквото ще види и библиотекарят.
        const StudentIdentity me = InquiryRepository().identity(user.email);
        sendJson(res, 200, QJsonObject{{QStringLiteral("identity"), QJsonObject{{QStringLiteral("name"), me.name},
                                                                                {QStringLiteral("faculty"), me.faculty}}},
                                       {QStringLiteral("items"), items}});
    });

    route("POST", "/api/v1/inquiries", CompleteProfile, [this](const ApiUser &user, const httplib::Request &req, httplib::Response &res) {
        if (user.isLibrarian()) {
            sendError(res, 403, QStringLiteral("Въпросите са само за студенти."));
            return;
        }
        const QJsonObject body = jsonBody(req).value_or(QJsonObject());
        // Няма стойност по подразбиране: пропуснато поле не бива да издаде
        // името на студент, който е искал да остане анонимен.
        const QJsonValue anonymous = body.value(QStringLiteral("anonymous"));
        if (!anonymous.isBool()) {
            sendError(res, 422, QStringLiteral("Изберете дали въпросът е с името ви или анонимен."));
            return;
        }
        if (!mayWriteToday(user, res))
            return;
        const QString about = body.value(QStringLiteral("about")).toString();
        const QString text = body.value(QStringLiteral("text")).toString();
        const InquiryRepository repository;
        InquiryOwner owner = inquiryOwner(user, req);
        QString error;
        int id = 0;
        if (anonymous.toBool()) {
            owner.keys = repository.liveKeys(owner.keys);
            if (owner.keys.size() >= kMaxAnonymousQuestions) {
                sendError(res, 422, QStringLiteral("Имате твърде много анонимни въпроси. Изтрийте някой от старите."));
                return;
            }
            QString key;
            id = repository.askAnonymously(about, text, &key, &error);
            if (id) {
                owner.keys << key;
                setQuestionKeys(res, user, owner.keys);
            }
        } else {
            id = repository.ask(user.email, about, text, &error);
        }
        if (!id) {
            sendError(res, 422, error);
            return;
        }
        writtenToday.add(user.email);
        sendInquiry(res, owner, id);
    });

    // Чуждият въпрос изглежда точно като несъществуващ.
    const auto sendProblem = [](httplib::Response &res, const QString &error) {
        if (error.isEmpty())
            sendError(res, 404, QStringLiteral("Няма такъв въпрос. Може би вече е изтрит."));
        else
            sendError(res, 422, error);
    };

    route("POST", R"(/api/v1/inquiries/(\d+)/messages)", CompleteProfile, [this, sendProblem](const ApiUser &user, const httplib::Request &req, httplib::Response &res) {
        if (!mayWriteToday(user, res))
            return;
        const int id = fromStd(req.matches[1]).toInt();
        const InquiryOwner owner = inquiryOwner(user, req);
        QString error;
        if (!InquiryRepository().write(owner, id, jsonBody(req).value_or(QJsonObject()).value(QStringLiteral("text")).toString(), &error)) {
            sendProblem(res, error);
            return;
        }
        writtenToday.add(user.email);
        sendInquiry(res, owner, id);
    });

    // Студентът е видял отговора - до кое съобщение включително.
    route("PUT", R"(/api/v1/inquiries/(\d+)/seen)", CompleteProfile, [this, sendProblem](const ApiUser &user, const httplib::Request &req, httplib::Response &res) {
        const int message = jsonBody(req).value_or(QJsonObject()).value(QStringLiteral("message")).toInt();
        QString error;
        if (InquiryRepository().markSeen(inquiryOwner(user, req), fromStd(req.matches[1]).toInt(), message, &error))
            sendJson(res, 200, QJsonObject{});
        else
            sendProblem(res, error);
    });

    route("DELETE", R"(/api/v1/inquiries/(\d+))", CompleteProfile, [this, sendProblem](const ApiUser &user, const httplib::Request &req, httplib::Response &res) {
        QString error;
        if (InquiryRepository().removeOwn(inquiryOwner(user, req), fromStd(req.matches[1]).toInt(), &error))
            sendJson(res, 200, QJsonObject{});
        else
            sendProblem(res, error);
    });
}

// ИИ с акаунта на студента в OpenRouter. Всичко, което чака OpenRouter, е
// извън нишката на базата (inWorker = false).
void ApiServer::Impl::registerAi()
{
    route("GET", "/api/v1/ai", CompleteProfile, [this](const ApiUser &user, const httplib::Request &req, httplib::Response &res) {
        sendJson(res, 200, aiJson(aiAccount(user, req).has_value()));
    });

    // Колко въпроса остават днес. Отделно от горното, защото чака OpenRouter,
    // а панелът трябва да се отвори веднага. {} = броят не е известен.
    route("GET", "/api/v1/ai/quota", CompleteProfile, [this](const ApiUser &user, const httplib::Request &req, httplib::Response &res) {
        const auto account = aiAccount(user, req);
        AiError error;
        const auto quota = account ? ai.quota(account->key, &error) : std::nullopt;
        if (!error.message.isEmpty()) {
            sendAiError(res, error);
            return;
        }
        sendJson(res, 200, quota ? QJsonObject{{QStringLiteral("limit"), quota->limit},
                                               {QStringLiteral("remaining"), quota->remaining}}
                                 : QJsonObject{});
    }, false);

    // Връщане от входа: еднократният код + тайната на браузъра -> ключ.
    route("POST", "/api/v1/ai/connect", CompleteProfile, [this](const ApiUser &user, const httplib::Request &req, httplib::Response &res) {
        const QJsonObject body = jsonBody(req).value_or(QJsonObject());
        AiError error;
        const auto key = ai.exchangeCode(body.value(QStringLiteral("code")).toString(),
                                         body.value(QStringLiteral("verifier")).toString(), &error);
        if (!key) {
            sendAiError(res, error);
            return;
        }
        setAiCookie(res, AiAssistant::toCookie({user.email, *key}));
        sendJson(res, 200, aiJson(true));
    }, false);

    route("DELETE", "/api/v1/ai", LoggedIn, [this](const ApiUser &, const httplib::Request &, httplib::Response &res) {
        setAiCookie(res, {});
        sendJson(res, 200, aiJson(false));
    });

    // Въпрос към ИИ. Отговорът идва на части - по един JSON на ред:
    // {"text":"..."} ... и накрая {"done":true,"model":"..."} или {"error":"..."}.
    route("POST", R"(/api/v1/editions/(\d+)/explain)", CompleteProfile, [this](const ApiUser &user, const httplib::Request &req, httplib::Response &res) {
        const auto account = aiAccount(user, req);
        if (!account) {
            sendError(res, 409, QStringLiteral("Първо влезте в OpenRouter."), QStringLiteral("ai_key"));
            return;
        }
        std::optional<Edition> edition;
        runInWorker([&] { edition = editionFromPath(req, res); });
        if (!edition)
            return;
        const QJsonObject body = jsonBody(req).value_or(QJsonObject());
        AiQuestion q;
        q.task = body.value(QStringLiteral("task")).toString();
        q.question = body.value(QStringLiteral("question")).toString();
        q.passage = body.value(QStringLiteral("passage")).toString();
        q.pageText = body.value(QStringLiteral("pageText")).toString();
        q.page = body.value(QStringLiteral("page")).toVariant().toString();
        q.turns = body.value(QStringLiteral("turns")).toArray();
        q.bookTitle = edition->title;   // от базата, не от заявката
        q.bookAuthor = edition->author;
        QString invalid;
        const auto messages = AiAssistant::buildMessages(q, &invalid);
        if (!messages) {
            sendError(res, 422, invalid);
            return;
        }
        AiError error;
        const auto answer = ai.ask(*account, *messages, &error);
        if (!answer) {
            sendAiError(res, error);
            return;
        }

        const auto send = [](httplib::DataSink &sink, const QJsonObject &o) {
            const std::string line = QJsonDocument(o).toJson(QJsonDocument::Compact).toStdString() + '\n';
            return sink.write(line.data(), line.size());
        };
        // httplib вика функцията, докато тя не каже done(). Върне ли false
        // (студентът е затворил), answer се унищожава и заявката към
        // OpenRouter спира.
        res.set_chunked_content_provider("application/x-ndjson", [answer, send](size_t, httplib::DataSink &sink) {
            QString text;
            switch (answer->next(&text, 500)) {
            case AiAnswer::Next::Text:
                return send(sink, {{QStringLiteral("text"), text}});
            case AiAnswer::Next::Waiting:
                return sink.is_writable();
            case AiAnswer::Next::Done:
                send(sink, {{QStringLiteral("done"), true}, {QStringLiteral("model"), answer->model()}});
                break;
            case AiAnswer::Next::Failed:
                send(sink, {{QStringLiteral("error"), text}});
                break;
            }
            sink.done();
            return true;
        });
    }, false);
}

// Кратко резюме на книга. Първият, който го поиска, чака търсенето и ИИ, а
// после готовото го виждат всички - и тези без ИИ.
void ApiServer::Impl::registerSummaries()
{
    route("POST", R"(/api/v1/editions/(\d+)/summary)", CompleteProfile, [this](const ApiUser &user, const httplib::Request &req, httplib::Response &res) {
        std::optional<Edition> book;
        std::optional<EditionSummary> ready;
        bool libraryPays = false;
        const auto load = [&] {
            book = editionFromPath(req, res);
            if (book)
                ready = EditionSummaryRepository().find(book->id);
            libraryPays = librarySummaries.of(user.email) < kMaxLibrarySummaries;
        };
        runInWorker(load);
        if (!book)
            return;

        // Първо акаунтът на библиотеката - въпросите на студента остават за
        // „Обясни“. Неговият е резерва, а ако и той липсва, трябва вход.
        QList<AiAccount> accounts;
        if (const QString key = searchKeys.current().openRouterKey; !key.isEmpty() && libraryPays)
            accounts.append({QStringLiteral("library"), key});
        const auto own = aiAccount(user, req);
        if (own)
            accounts.append(*own);
        const auto needsLogin = [&res] {
            sendError(res, 409, QStringLiteral("За тази книга още няма резюме. Влезте в OpenRouter, за да го направим."),
                      QStringLiteral("ai_key"));
        };
        if (!ready && accounts.isEmpty()) {
            needsLogin();
            return;
        }

        // Ако в интернет няма нищо за книгата, приложението праща текста на
        // първите ѝ страници. Не можем да проверим дали наистина е от нея,
        // затова такова резюме получава само този студент - не се записва.
        const QString pages = jsonBody(req).value_or(QJsonObject()).value(QStringLiteral("pages")).toString().trimmed();
        std::unique_lock<std::mutex> turn;
        const auto order = summaryTurn(book->id);
        if (!ready && pages.isEmpty()) {
            turn = std::unique_lock<std::mutex>(*order);
            runInWorker(load); // докато сме чакали, може вече да е готово
            if (!book)
                return;
        }
        if (ready) {
            sendJson(res, 200, summaryJson(*ready, true));
            return;
        }

        EditionSummary summary;
        QJsonArray messages;
        if (pages.isEmpty()) {
            const BookSources::Found found = bookSources.find(*book);
            if (found.texts.isEmpty()) {
                sendError(res, 404, found.complete ? QStringLiteral("В интернет няма описание на тази книга.")
                                                   : QStringLiteral("Източниците в интернет не отговарят. Опитайте по-късно."),
                          QStringLiteral("nothing_found"));
                return;
            }
            for (const BookText &t : found.texts)
                summary.sources.append({t.name, t.url});
            messages = BookSummary::fromSources(*book, found.texts);
        } else {
            messages = BookSummary::fromFirstPages(*book, pages);
        }

        if (accounts.size() > (own ? 1 : 0)) // участва и библиотеката
            runInWorker([&] { librarySummaries.add(user.email); });
        AiError error;
        switch (writeSummary(accounts, messages, &summary, &error)) {
        case BookSummary::Verdict::Nothing:
            sendError(res, 404, QStringLiteral("От намереното не се разбира за какво е книгата."), QStringLiteral("nothing_found"));
            return;
        case BookSummary::Verdict::Bad:
            // Отказан ключ на библиотеката не е грешка на студента.
            if (!own && !error.code.isEmpty())
                needsLogin();
            else
                sendAiError(res, error);
            return;
        case BookSummary::Verdict::Good:
            break;
        }
        if (pages.isEmpty())
            runInWorker([&] { EditionSummaryRepository().save(book->id, summary, nullptr); });
        sendJson(res, 200, summaryJson(summary, pages.isEmpty()));
    }, false);
}

void ApiServer::Impl::registerWebApp()
{
    // Заглавия за сигурност на всеки отговор.
    http.set_post_routing_handler([](const httplib::Request &req, httplib::Response &res) {
        res.set_header("X-Content-Type-Options", "nosniff");
        res.set_header("Referrer-Policy", "same-origin");
        if (req.path.rfind("/api/", 0) != 0) {
            // CSP: скриптове само от нас и от Google (бутона за вход).
            // 'wasm-unsafe-eval' позволява WebAssembly (преводачът и гласът),
            // но НЕ и eval() на текст - защитата от XSS остава.
            // media-src blob: - звукът се създава в самия браузър.
            res.set_header("Content-Security-Policy",
                           "default-src 'self'; "
                           "script-src 'self' 'wasm-unsafe-eval' https://accounts.google.com/gsi/client; "
                           "frame-src https://accounts.google.com/gsi/; "
                           "connect-src 'self' https://accounts.google.com/gsi/; "
                           "style-src 'self' 'unsafe-inline' https://accounts.google.com/gsi/style; "
                           "img-src 'self' data: blob: https://*.googleusercontent.com; "
                           "media-src 'self' blob:; "
                           "worker-src 'self' blob:; object-src 'none'; base-uri 'self'; frame-ancestors 'none'");
        }
    });

    if (options.webRoot.isEmpty() || !QFileInfo::exists(QDir(options.webRoot).filePath(QStringLiteral("index.html"))))
        return;
    http.set_mount_point("/", toStd(options.webRoot));
    // Едностранично приложение: адреси като /book/5 нямат файл - връщаме
    // index.html и приложението само показва правилния екран.
    const QString index = QDir(options.webRoot).filePath(QStringLiteral("index.html"));
    http.set_error_handler([index](const httplib::Request &req, httplib::Response &res) {
        if (res.status != 404 || req.method != "GET" || req.path.rfind("/api/", 0) == 0)
            return httplib::Server::HandlerResponse::Unhandled;
        QFile file(index);
        if (!file.open(QIODevice::ReadOnly))
            return httplib::Server::HandlerResponse::Unhandled;
        res.status = 200;
        res.set_content(file.readAll().toStdString(), "text/html; charset=utf-8");
        return httplib::Server::HandlerResponse::Handled;
    });
}

// --- ApiServer --------------------------------------------------------------

ApiServer::ApiServer(Options options)
    : d(std::make_unique<Impl>(std::move(options)))
{
    d->worker.setObjectName(QStringLiteral("database"));
    d->workerContext = new QObject;
    d->workerContext->moveToThread(&d->worker);
    QObject::connect(&d->worker, &QThread::finished, d->workerContext, &QObject::deleteLater);
    d->worker.start();
}

ApiServer::~ApiServer()
{
    stop();
    d->worker.quit();
    d->worker.wait();
}

bool ApiServer::start(const QString &host, int port, QString *errorMessage)
{
    bool opened = false;
    QString error;
    d->runInWorker([&] { opened = Database::open(d->options.databasePath, &error); });
    if (!opened) {
        if (errorMessage)
            *errorMessage = error;
        return false;
    }
    d->http.set_payload_max_length(1024 * 1024); // API заявките са малки
    d->http.set_tcp_nodelay(true); // отговорът на ИИ тръгва дума по дума, без изчакване да се събере пакет
    d->registerRoutes();
    d->registerWebApp();

    if (port == 0) {
        d->port = d->http.bind_to_any_port(toStd(host));
    } else if (d->http.bind_to_port(toStd(host), port)) {
        d->port = port;
    } else {
        d->port = -1;
    }
    if (d->port <= 0) {
        if (errorMessage)
            *errorMessage = QStringLiteral("Портът %1 на %2 не може да бъде зает.").arg(port).arg(host);
        d->runInWorker([] { Database::close(); });
        return false;
    }
    d->http.run();
    return true;
}

void ApiServer::stop()
{
    if (d->http.isRunning()) {
        d->http.finish();
        d->runInWorker([] { Database::close(); });
    }
}

int ApiServer::port() const
{
    return d->port;
}

void ApiServer::runInWorker(const std::function<void()> &f)
{
    d->runInWorker(f);
}
