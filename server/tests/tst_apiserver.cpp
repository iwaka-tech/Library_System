// Тестове на сървъра с истински HTTP заявки: стартира се ApiServer на
// свободен порт, а тестът е клиент (httplib::Client). Google е заменен с
// фалшив сървър, който "потвърждава" или отказва токена.

#include "apiserver.h"
#include "apisessions.h"
#include "editionrepository.h"
#include "editionsummary.h"
#include "httpserver.h"
#include "inquiries.h"
#include "notes.h"
#include "readingstats.h"
#include "studentrepository.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QTemporaryDir>
#include <QUrlQuery>
#include <QtTest>

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

namespace {

QJsonObject obj(const httplib::Result &r)
{
    return QJsonDocument::fromJson(QByteArray::fromStdString(r->body)).object();
}

QJsonArray arr(const httplib::Result &r)
{
    return QJsonDocument::fromJson(QByteArray::fromStdString(r->body)).array();
}

std::string json(const QJsonObject &o)
{
    return QJsonDocument(o).toJson(QJsonDocument::Compact).toStdString();
}

// id_token с дадените данни (подписът е фалшив - проверява го "Google").
QByteArray fakeIdToken(const QJsonObject &claims)
{
    const auto b64 = [](const QByteArray &b) {
        return b.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
    };
    return b64(R"({"alg":"RS256"})") + '.' + b64(QJsonDocument(claims).toJson(QJsonDocument::Compact)) + ".sig";
}

} // namespace

class TestApiServer : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();
    void init();
    void cleanup();

    void requestsRunInQtThreads();
    void threadsAreSafeWithMinGW();
    void health();
    void protectedWithoutLogin();
    void secondServerCannotTakeThePort();
    void devLoginRejectsForeignDomain();
    void devLoginOnlyOnLocalAddress();
    void devLoginSetsHttpOnlyCookie();
    void tokenIsStoredHashed();
    void forgedCookieIsRejected();
    void catalogNeedsCompleteProfile();
    void profileValidation();
    void catalogSearchAndFilter();
    void searchIsNotSqlInjectable();
    void editionDetailAndUnknownId();
    void contentFullAndRange();
    void progressRoundTrip();
    void bookmarksRoundTrip();
    void bookmarksArePrivateAndValidated();
    void notesWithQuotes();
    void notesArePrivateAndValidated();
    void questionWithNameIsAnswered();
    void anonymousQuestionIsReadOnlyByItsBrowser();
    void anonymityMustBeChosen();
    void questionsArePrivateAndValidated();
    void questionsHaveDailyLimit();
    void sharedComputerForgetsQuestions();
    void deleteMeRemovesQuestions();
    void aiNeedsConnection();
    void aiConnectWithLogin();
    void aiQuota();
    void aiExplainStreams();
    void aiConversationAndValidation();
    void aiErrors();
    void aiBusyModelIsRetried();
    void aiStopsWhenStudentLeaves();
    void aiCookieBelongsToOneStudent();
    void summaryIsWrittenOnceForEveryone();
    void summaryNeedsAi();
    void summaryWithLibraryKey();
    void libraryKeyHasDailyLimit();
    void summaryFromFirstPagesIsPrivate();
    void badSummaryIsNotShown();
    void summaryForTwoAtOnce();
    void readingSessionIdempotent();
    void readingSessionValidation();
    void postWithoutJsonIsRejected();
    void logoutEndsSession();
    void deleteMeRemovesData();
    void googleLoginAccepted();
    void googleLoginRejectedByGoogle();
    void googleLoginWrongDomain();
    void scholarSearchNormalizes();
    void scholarSearchPassesFiltersAndKey();
    void scholarSearchIsCached();
    void scholarRequestsGoTogether();
    void scholarFiltersAreValidated();
    void editionsYearFilter();
    void scholarSearchErrors();
    void scholarSearchKeepsSymbols();
    void searchSourcesAreListed();
    void searchInOneDatabase();
    void resourcesHaveSearchTemplate();
    void webAppFallbackToIndex();
    void apiUnknownPathIs404Json();

private:
    httplib::Client client() const;
    httplib::Headers loginAsStudent(const QString &email = QStringLiteral("ivan@trakia-uni.bg"));
    void completeProfile(const httplib::Headers &auth);
    httplib::Headers student(const QString &email); // влязъл и с попълнен профил
    // Същият студент, но със свързан ИИ (добавена бисквитка lib_ai).
    httplib::Headers withAi(const httplib::Headers &auth);
    void startFakeAi();
    // Нова книга, за която „Уикипедия“ знае; думи в заглавието ѝ управляват ИИ.
    int addBook(const QString &title);
    httplib::Result summary(int book, const httplib::Headers &auth, const QJsonObject &body = {});
    std::optional<EditionSummary> savedSummary(int book);

    QTemporaryDir m_dir;
    std::unique_ptr<ApiServer> m_server;
    HttpServer m_fakeGoogle;
    int m_googlePort = 0;
    int m_googleStatus = 200; // какво да отговори фалшивият Google
    std::atomic<int> m_openAlexHits{0};
    std::mutex m_openAlexMutex;
    std::string m_openAlexLastQuery; // последната заявка за резултати
    std::vector<std::string> m_openAlexFacetQueries; // заявките за броячи
    int m_openAlexTogether = 0; // колко заявки "together" са дошли, преди да отговорим на първата
    std::condition_variable m_openAlexArrived;
    std::mutex m_aiMutex;
    std::string m_aiBody; // последната заявка към фалшивия OpenRouter
    httplib::Headers m_aiHeaders;
    std::atomic<int> m_aiQuestions{0};  // колко пъти е питан
    std::atomic<int> m_aiRemaining{47}; // оставащи въпроси; -1 = не казва
    std::atomic<bool> m_aiAborted{false};
    int m_pdfId = 0;
    QList<int> m_addedBooks; // от addBook(); изтриват се след всеки тест
    int m_epubId = 0;
    QByteArray m_pdfBytes;
};

void TestApiServer::initTestCase()
{
    QVERIFY(m_dir.isValid());
    // Името на нишката, която обслужва заявката.
    m_fakeGoogle.Get("/thread", [](const httplib::Request &, httplib::Response &res) {
        res.set_content(QThread::currentThread()->objectName().toStdString(), "text/plain");
    });
    // Фалшив Google tokeninfo: връща aud = test-client, ако m_googleStatus == 200.
    m_fakeGoogle.Get("/tokeninfo", [this](const httplib::Request &, httplib::Response &res) {
        res.status = m_googleStatus;
        res.set_content(R"({"aud":"test-client"})", "application/json");
    });
    // Фалшив OpenAlex: две публикации; "limit" връща 429 (изчерпан лимит), а
    // "overload" - 503 (претоварен: тогава не приема търсене без ключ).
    m_fakeGoogle.Get("/works", [this](const httplib::Request &req, httplib::Response &res) {
        ++m_openAlexHits;
        if (req.get_param_value("search") == "limit") {
            res.status = 429;
            return;
        }
        if (req.get_param_value("search") == "overload") {
            res.status = 503;
            return;
        }
        if (req.get_param_value("search") == "together") { // не отговаря, докато не дойдат и трите
            std::unique_lock<std::mutex> lock(m_openAlexMutex);
            ++m_openAlexTogether;
            m_openAlexArrived.notify_all();
            if (!m_openAlexArrived.wait_for(lock, std::chrono::seconds(5), [this] { return m_openAlexTogether == 3; })) {
                res.status = 500;
                return;
            }
        }
        if (req.has_param("group_by")) {
            {
                std::lock_guard<std::mutex> lock(m_openAlexMutex);
                m_openAlexFacetQueries.push_back(req.target);
            }
            if (req.get_param_value("group_by") == "type")
                res.set_content(R"({"group_by":[{"key":"article","count":500},{"key":"book","count":7},
                                   {"key":"erratum","count":3}]})", "application/json");
            else
                res.set_content(R"({"group_by":[{"key":"https://openalex.org/fields/27","count":42}]})",
                                "application/json");
            return;
        }
        {
            std::lock_guard<std::mutex> lock(m_openAlexMutex);
            m_openAlexLastQuery = req.target;
        }
        res.set_content(R"json({"meta":{"count":790615},"results":[
            {"id":"https://openalex.org/W1","doi":"https://doi.org/10.1/abc",
             "display_name":"Light reactions in <i>C4</i> plants","publication_year":2016,
             "authorships":[{"author":{"display_name":"A. One"}},{"author":{"display_name":"B. Two"}},
                            {"author":{"display_name":"C. Three"}},{"author":{"display_name":"D. Four"}},
                            {"author":{"display_name":"E. Five"}},{"author":{"display_name":"F. Six"}}],
             "primary_location":{"source":{"display_name":"Plant Journal"}},
             "open_access":{"is_oa":true,"oa_url":"https://example.org/paper.pdf"},
             "cited_by_count":42,"type":"article",
             "abstract_inverted_index":{"Plants":[0],"convert":[1],"light":[2,4],"into":[3]}},
            {"id":"https://openalex.org/W2","doi":null,"display_name":"Second","publication_year":2020,
             "authorships":[],"primary_location":null,
             "open_access":{"is_oa":true,"oa_url":"javascript:alert(1)"},
             "cited_by_count":0,"type":"book","abstract_inverted_index":null}]})json", "application/json");
    });
    // Фалшив PubMed без резултати (подробните проверки са в tst_databasesearch).
    m_fakeGoogle.Get("/pubmed/esearch.fcgi", [](const httplib::Request &, httplib::Response &res) {
        res.set_content(R"({"esearchresult":{"count":"0","idlist":[]}})", "application/json");
    });
    startFakeAi();
    m_googlePort = m_fakeGoogle.bind_to_any_port("127.0.0.1");
    m_fakeGoogle.run();

    QDir(m_dir.path()).mkpath(QStringLiteral("web"));
    QFile index(m_dir.filePath(QStringLiteral("web/index.html")));
    QVERIFY(index.open(QIODevice::WriteOnly));
    index.write("<!doctype html><title>app</title>");
    index.close();

    ApiServer::Options o;
    o.databasePath = m_dir.filePath(QStringLiteral("library.db"));
    o.filesRoot = m_dir.filePath(QStringLiteral("files"));
    o.webRoot = m_dir.filePath(QStringLiteral("web"));
    o.googleClientId = QStringLiteral("test-client");
    o.tokenInfoUrl = QUrl(QStringLiteral("http://127.0.0.1:%1/tokeninfo").arg(m_googlePort));
    o.openAlexUrl = QUrl(QStringLiteral("http://127.0.0.1:%1").arg(m_googlePort));
    o.openAlexKey = QStringLiteral("test-openalex-key");
    // Никой тест не бива да стига до истинските бази.
    o.pubMedUrl = QUrl(QStringLiteral("http://127.0.0.1:%1/pubmed").arg(m_googlePort));
    o.proQuestUrl = o.scopusUrl = o.webOfScienceUrl = QUrl(QStringLiteral("http://127.0.0.1:%1/none").arg(m_googlePort));
    o.aiBaseUrl = QStringLiteral("http://127.0.0.1:%1/openrouter").arg(m_googlePort);
    o.searchKeysFile = m_dir.filePath(QStringLiteral("server-keys.ini")); // засега го няма
    const QString sources = QStringLiteral("http://127.0.0.1:%1/sources").arg(m_googlePort);
    o.bookSources = {sources + QStringLiteral("/wiki"), sources, sources + QStringLiteral("/web")};
    o.devLogin = true;
    o.secureCookie = false;
    m_server = std::make_unique<ApiServer>(o);
    QString error;
    QVERIFY2(m_server->start(QStringLiteral("127.0.0.1"), 0, &error), qPrintable(error));

    // Две издания: PDF и EPUB (минимални, но с правилни "магически" байтове).
    m_pdfBytes = "%PDF-1.4\n" + QByteArray(5000, 'x') + "\n%%EOF\n";
    QFile pdf(m_dir.filePath(QStringLiteral("lekcii.pdf")));
    QVERIFY(pdf.open(QIODevice::WriteOnly));
    pdf.write(m_pdfBytes);
    pdf.close();
    m_server->runInWorker([&] {
        EditionRepository repo{FileStore(m_dir.filePath(QStringLiteral("files")))};
        Edition e = *repo.prepareFromFile(m_dir.filePath(QStringLiteral("lekcii.pdf")), nullptr);
        e.title = QStringLiteral("Лекции по химия");
        e.author = QStringLiteral("Мария Петрова");
        e.categoryId = 4; // Учебници (начални категории)
        QVERIFY(repo.insert(e, m_dir.filePath(QStringLiteral("lekcii.pdf")), nullptr));
        m_pdfId = e.id;
        QSqlQuery q;
        QVERIFY(q.exec("INSERT INTO e_editions (title, author, category_id, file_name, format, file_size, sha256)"
                       " VALUES ('Под игото', 'Иван Вазов', 1, 'vazov.epub', 'epub', 10, '"
                       + QString(64, QLatin1Char('b')) + "')"));
        m_epubId = q.lastInsertId().toInt();
    });
}

void TestApiServer::cleanupTestCase()
{
    m_server.reset();
    m_fakeGoogle.finish();
}

void TestApiServer::init()
{
    m_googleStatus = 200;
    m_aiRemaining = 47;
    m_aiQuestions = 0;
}

void TestApiServer::cleanup()
{
    if (!m_addedBooks.isEmpty())
        m_server->runInWorker([this] {
            for (int id : std::as_const(m_addedBooks))
                QVERIFY(QSqlQuery().exec(QStringLiteral("DELETE FROM e_editions WHERE id = %1").arg(id)));
        });
    m_addedBooks.clear();
    QFile::remove(m_dir.filePath(QStringLiteral("server-keys.ini")));
}

httplib::Client TestApiServer::client() const
{
    httplib::Client c("127.0.0.1", m_server->port());
    c.set_connection_timeout(5);
    c.set_read_timeout(10);
    return c;
}

httplib::Headers TestApiServer::loginAsStudent(const QString &email)
{
    auto r = client().Post("/api/v1/auth/dev", json({{"email", email}, {"name", "Иван Петров"}}), "application/json");
    if (!r || r->status != 200)
        return {};
    // Бисквитката от Set-Cookie (само "име=стойност").
    const std::string cookie = r->get_header_value("Set-Cookie");
    return {{"Cookie", cookie.substr(0, cookie.find(';'))}};
}

void TestApiServer::completeProfile(const httplib::Headers &auth)
{
    auto fields = arr(client().Get("/api/v1/profile-fields", auth));
    QJsonObject values;
    for (const QJsonValue &v : fields) {
        const QJsonObject f = v.toObject();
        const QString kind = f.value("kind").toString();
        const QString value = kind == "choice" ? f.value("options").toArray().first().toString()
                              : kind == "number" ? QStringLiteral("2101234567")
                              : kind == "phone"  ? QStringLiteral("0888123456")
                                                 : QStringLiteral("Информатика");
        values.insert(QString::number(f.value("id").toInt()), value);
    }
    auto r = client().Put("/api/v1/me/profile", auth, json({{"values", values}}), "application/json");
    QVERIFY(r);
    QCOMPARE(r->status, 200);
}

// Заявките вървят в нишки на Qt, а не в std::thread на httplib. Защо това е
// важно - вж. httpserver.h.
void TestApiServer::requestsRunInQtThreads()
{
    httplib::Client google("127.0.0.1", m_googlePort);
    const auto r = google.Get("/thread");
    QVERIFY(r);
    QCOMPARE(r->body, std::string("requests"));
}

// Повредата на паметта, описана в httpserver.h, се вижда веднъж на около сто
// пускания. Затова проверяваме двете правила срещу нея, а не последиците.
void TestApiServer::threadsAreSafeWithMinGW()
{
    const auto codeOf = [](const QString &path) { // без коментарите
        static const QRegularExpression comment(QStringLiteral("//[^\\n]*"));
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()).remove(comment) : QString();
    };
    static const QRegularExpression unsafe(QStringLiteral("\\b(std::(thread|jthread|async)|thread_local)\\b"));
    int files = 0;
    for (const char *folder : {"../src", "../../src"}) { // сървърът и програмата на библиотекаря
        const QDir dir(QFINDTESTDATA(folder));
        for (const QString &name : dir.entryList({QStringLiteral("*.cpp"), QStringLiteral("*.h")})) {
            const QString code = codeOf(dir.filePath(name));
            QVERIFY2(!code.isEmpty() && !code.contains(unsafe), qPrintable(name));
            ++files;
        }
    }
    QVERIFY2(files > 50, qPrintable(QString::number(files))); // папките наистина са намерени

    // В httplib са останали пет: в частите за Mbed TLS и wolfSSL, които не
    // включваме. Друг брой значи нова версия - поправките се нанасят пак.
    QCOMPARE(codeOf(QFINDTESTDATA("../third_party/cpp-httplib/httplib.h")).count(QLatin1String("thread_local")), 5);
}

void TestApiServer::health()
{
    auto r = client().Get("/api/v1/health");
    QVERIFY(r);
    QCOMPARE(r->status, 200);
    QCOMPARE(obj(r).value("status").toString(), QStringLiteral("ok"));
    QCOMPARE(r->get_header_value("X-Content-Type-Options"), std::string("nosniff"));
}

// Под Windows httplib сам би пуснал и втори сървър на същия порт (вж. httpserver.h).
void TestApiServer::secondServerCannotTakeThePort()
{
    HttpServer second, third;
    QVERIFY(!second.bind_to_port("127.0.0.1", m_server->port()));
    QVERIFY(third.bind_to_any_port("127.0.0.1") > 0); // на свободен порт може
}

void TestApiServer::protectedWithoutLogin()
{
    for (const char *path : {"/api/v1/me", "/api/v1/editions", "/api/v1/resources"}) {
        auto r = client().Get(path);
        QVERIFY(r);
        QCOMPARE(r->status, 401);
        QCOMPARE(obj(r).value("code").toString(), QStringLiteral("unauthorized"));
    }
}

void TestApiServer::devLoginRejectsForeignDomain()
{
    auto r = client().Post("/api/v1/auth/dev", json({{"email", "someone@gmail.com"}}), "application/json");
    QVERIFY(r);
    QCOMPARE(r->status, 403);
    QVERIFY(r->get_header_value("Set-Cookie").empty());
}

// Чужд сайт, чието име сочи към 127.0.0.1: заявката идва от този компютър, но
// в Host е името на сайта. Без парола оттам не се влиза.
void TestApiServer::devLoginOnlyOnLocalAddress()
{
    const std::string body = json({{"email", "maria@trakia-uni.bg"}});
    const auto status = [&](const std::string &host) {
        const auto r = client().Post("/api/v1/auth/dev", httplib::Headers{{"Host", host}}, body, "application/json");
        return r ? r->status : 0;
    };
    QCOMPARE(status("example.com:8090"), 404);
    QCOMPARE(status("localhost.example.com"), 404);
    QCOMPARE(status("localhost:8090"), 200);
    QCOMPARE(status("[::1]:8090"), 200);
}

void TestApiServer::devLoginSetsHttpOnlyCookie()
{
    auto r = client().Post("/api/v1/auth/dev", json({{"email", "Maria@Trakia-Uni.bg"}}), "application/json");
    QVERIFY(r);
    QCOMPARE(r->status, 200);
    const QString cookie = QString::fromStdString(r->get_header_value("Set-Cookie"));
    QVERIFY(cookie.startsWith("lib_session="));
    QVERIFY(cookie.contains("HttpOnly"));
    QVERIFY(cookie.contains("SameSite=Strict"));
    QCOMPARE(obj(r).value("email").toString(), QStringLiteral("maria@trakia-uni.bg"));
    QCOMPARE(obj(r).value("profileComplete").toBool(), false);
}

void TestApiServer::tokenIsStoredHashed()
{
    const httplib::Headers auth = loginAsStudent();
    const QString token = QString::fromStdString(auth.begin()->second).section('=', 1);
    QVERIFY(!token.isEmpty());
    int raw = -1, hashed = -1;
    m_server->runInWorker([&] {
        QSqlQuery q;
        q.prepare("SELECT COUNT(*) FROM api_sessions WHERE token_hash = ?");
        q.addBindValue(token);
        q.exec();
        q.next();
        raw = q.value(0).toInt();
        q.addBindValue(ApiSessions::hash(token));
        q.exec();
        q.next();
        hashed = q.value(0).toInt();
    });
    QCOMPARE(raw, 0);
    QCOMPARE(hashed, 1);
}

void TestApiServer::forgedCookieIsRejected()
{
    auto r = client().Get("/api/v1/me", httplib::Headers{{"Cookie", "lib_session=forged-token"}});
    QVERIFY(r);
    QCOMPARE(r->status, 401);
}

void TestApiServer::catalogNeedsCompleteProfile()
{
    const auto auth = loginAsStudent(QStringLiteral("new.student@trakia-uni.bg"));
    auto r = client().Get("/api/v1/editions", auth);
    QVERIFY(r);
    QCOMPARE(r->status, 403);
    QCOMPARE(obj(r).value("code").toString(), QStringLiteral("profile_incomplete"));
    QCOMPARE(client().Get("/api/v1/me", auth)->status, 200); // профилът и "me" са достъпни
}

void TestApiServer::profileValidation()
{
    const auto auth = loginAsStudent(QStringLiteral("petar@trakia-uni.bg"));
    auto bad = client().Put("/api/v1/me/profile", auth, json({{"values", QJsonObject()}}), "application/json");
    QVERIFY(bad);
    QCOMPARE(bad->status, 422);
    QVERIFY(!obj(bad).value("error").toString().isEmpty());
    completeProfile(auth);
    QCOMPARE(obj(client().Get("/api/v1/me", auth)).value("profileComplete").toBool(), true);
    auto saved = obj(client().Get("/api/v1/me/profile", auth)).value("values").toObject();
    QVERIFY(saved.size() >= 5);
}

void TestApiServer::catalogSearchAndFilter()
{
    const auto auth = loginAsStudent();
    completeProfile(auth);
    QCOMPARE(arr(client().Get("/api/v1/editions", auth)).size(), 2);
    auto found = arr(client().Get("/api/v1/editions?q=%D1%85%D0%B8%D0%BC%D0%B8%D1%8F", auth)); // "химия"
    QCOMPARE(found.size(), 1);
    const QJsonObject e = found.first().toObject();
    QCOMPARE(e.value("title").toString(), QStringLiteral("Лекции по химия"));
    QCOMPARE(e.value("category").toString(), QStringLiteral("Учебници"));
    QCOMPARE(e.value("readable").toBool(), true);
    QCOMPARE(e.value("file").toString().size(), 16); // по него се познава сменена книга
    QCOMPARE(arr(client().Get("/api/v1/editions?category=1", auth)).size(), 1);
    QCOMPARE(arr(client().Get("/api/v1/editions?format=pdf", auth)).size(), 1);
    QVERIFY(arr(client().Get("/api/v1/categories", auth)).size() >= 6);
}

void TestApiServer::searchIsNotSqlInjectable()
{
    const auto auth = loginAsStudent();
    completeProfile(auth);
    auto r = client().Get("/api/v1/editions?q=%27%20OR%20%271%27%3D%271", auth); // ' OR '1'='1
    QVERIFY(r);
    QCOMPARE(r->status, 200);
    QCOMPARE(arr(r).size(), 0);
}

void TestApiServer::editionDetailAndUnknownId()
{
    const auto auth = loginAsStudent();
    completeProfile(auth);
    auto r = client().Get(QStringLiteral("/api/v1/editions/%1").arg(m_pdfId).toStdString(), auth);
    QVERIFY(r);
    QCOMPARE(r->status, 200);
    QCOMPARE(obj(r).value("author").toString(), QStringLiteral("Мария Петрова"));
    QCOMPARE(client().Get("/api/v1/editions/99999", auth)->status, 404);
}

void TestApiServer::contentFullAndRange()
{
    auto auth = loginAsStudent();
    completeProfile(auth);
    const std::string path = QStringLiteral("/api/v1/editions/%1/content").arg(m_pdfId).toStdString();
    auto full = client().Get(path, auth);
    QVERIFY(full);
    QCOMPARE(full->status, 200);
    QCOMPARE(QByteArray::fromStdString(full->body), m_pdfBytes);
    QCOMPARE(full->get_header_value("Content-Type"), std::string("application/pdf"));
    // Четецът на PDF иска части от файла.
    auth.emplace("Range", "bytes=0-7");
    auto part = client().Get(path, auth);
    QVERIFY(part);
    QCOMPARE(part->status, 206);
    QCOMPARE(QByteArray::fromStdString(part->body), m_pdfBytes.left(8));
    // EPUB-ът е само запис в базата, без файл.
    auth.erase("Range");
    QCOMPARE(client().Get(QStringLiteral("/api/v1/editions/%1/content").arg(m_epubId).toStdString(), auth)->status, 404);
    // Без вход - не.
    QCOMPARE(client().Get(path)->status, 401);
}

void TestApiServer::progressRoundTrip()
{
    const auto auth = loginAsStudent();
    completeProfile(auth);
    const std::string path = QStringLiteral("/api/v1/editions/%1/progress").arg(m_pdfId).toStdString();
    QCOMPARE(obj(client().Get(path, auth)).value("position").toString(), QString());
    QCOMPARE(client().Put(path, auth, json({{"position", "12"}}), "application/json")->status, 200);
    QCOMPARE(obj(client().Get(path, auth)).value("position").toString(), QStringLiteral("12"));
    QCOMPARE(client().Put(path, auth, json({{"position", ""}}), "application/json")->status, 422);
}

void TestApiServer::bookmarksRoundTrip()
{
    const auto auth = loginAsStudent(QStringLiteral("marks@trakia-uni.bg"));
    completeProfile(auth);
    const std::string path = QStringLiteral("/api/v1/editions/%1/bookmarks").arg(m_pdfId).toStdString();
    QCOMPARE(arr(client().Get(path, auth)).size(), 0);
    QCOMPARE(client().Put(path, auth, json({{"position", "100"}}), "application/json")->status, 200);
    QCOMPARE(client().Put(path, auth, json({{"position", "12"}, {"note", " за изпита "}}), "application/json")->status, 200);

    // Подредени са като числа (12 преди 100), бележката е без излишни интервали.
    QJsonArray list = arr(client().Get(path, auth));
    QCOMPARE(list.size(), 2);
    QCOMPARE(list[0].toObject().value("position").toString(), QStringLiteral("12"));
    QCOMPARE(list[0].toObject().value("note").toString(), QStringLiteral("за изпита"));
    QCOMPARE(list[1].toObject().value("position").toString(), QStringLiteral("100"));

    // Второ записване на същото място сменя бележката, не прави втора отметка.
    QCOMPARE(client().Put(path, auth, json({{"position", "12"}, {"note", "важно"}}), "application/json")->status, 200);
    list = arr(client().Get(path, auth));
    QCOMPARE(list.size(), 2);
    QCOMPARE(list[0].toObject().value("note").toString(), QStringLiteral("важно"));

    QCOMPARE(client().Delete(path, auth, json({{"position", "12"}}), "application/json")->status, 200);
    QCOMPARE(client().Delete(path, auth, json({{"position", "12"}}), "application/json")->status, 200); // вече я няма
    QCOMPARE(arr(client().Get(path, auth)).size(), 1);
}

void TestApiServer::bookmarksArePrivateAndValidated()
{
    const auto owner = loginAsStudent(QStringLiteral("owner@trakia-uni.bg"));
    completeProfile(owner);
    const auto other = loginAsStudent(QStringLiteral("other@trakia-uni.bg"));
    completeProfile(other);
    const std::string path = QStringLiteral("/api/v1/editions/%1/bookmarks").arg(m_pdfId).toStdString();
    QCOMPARE(client().Put(path, owner, json({{"position", "5"}}), "application/json")->status, 200);
    QCOMPARE(arr(client().Get(path, other)).size(), 0);
    // Чужда отметка не може да се изтрие, дори с подаден имейл.
    client().Delete(path, other, json({{"position", "5"}, {"email", "owner@trakia-uni.bg"}}), "application/json");
    QCOMPARE(arr(client().Get(path, owner)).size(), 1);

    QCOMPARE(client().Get(path)->status, 401);
    QCOMPARE(client().Put(path, owner, json({{"position", " "}}), "application/json")->status, 422);
    QCOMPARE(client().Put(path, owner, json({{"position", "6"}, {"note", QString(301, QChar('x'))}}), "application/json")->status, 422);
    QCOMPARE(client().Put("/api/v1/editions/99999/bookmarks", owner, json({{"position", "1"}}), "application/json")->status, 404);
}

httplib::Headers TestApiServer::student(const QString &email)
{
    const auto auth = loginAsStudent(email);
    completeProfile(auth);
    return auth;
}

httplib::Headers TestApiServer::withAi(const httplib::Headers &auth)
{
    auto r = client().Post("/api/v1/ai/connect", auth, json({{"code", "good-code"}, {"verifier", "my-verifier"}}), "application/json");
    if (!r || r->status != 200)
        return {};
    const std::string cookie = r->get_header_value("Set-Cookie");
    return {{"Cookie", auth.find("Cookie")->second + "; " + cookie.substr(0, cookie.find(';'))}};
}

void TestApiServer::notesWithQuotes()
{
    const auto auth = student(QStringLiteral("notes@trakia-uni.bg"));
    const std::string path = QStringLiteral("/api/v1/editions/%1/notes").arg(m_pdfId).toStdString();
    QCOMPARE(arr(client().Get(path, auth)).size(), 0);

    auto r = client().Post(path, auth,
                           json({{"body", "Важно за изпита [1], сравни с [2]"},
                                 {"quotes", QJsonArray{QJsonObject{{"number", 1}, {"position", "12"}, {"start", 340}, {"text", "Моларната маса е..."}},
                                                       QJsonObject{{"number", 2}, {"position", 15}, {"text", "Друг цитат"}}}}}),
                           "application/json");
    QCOMPARE(r->status, 201);
    const int id = obj(r).value("id").toInt();
    QVERIFY(id > 0);
    QVERIFY(!obj(r).value("createdAt").toString().isEmpty());

    QJsonArray list = arr(client().Get(path, auth));
    QCOMPARE(list.size(), 1);
    QJsonArray quotes = list[0].toObject().value("quotes").toArray();
    QCOMPARE(quotes.size(), 2);
    QCOMPARE(quotes[0].toObject().value("text").toString(), QStringLiteral("Моларната маса е..."));
    QCOMPARE(quotes[0].toObject().value("start").toInt(), 340);
    QCOMPARE(quotes[1].toObject().value("position").toString(), QStringLiteral("15"));

    // PUT заменя всичко: остава само цитат 2.
    const std::string one = "/api/v1/notes/" + std::to_string(id);
    r = client().Put(one, auth, json({{"body", "Само [2]"}, {"quotes", QJsonArray{quotes[1]}}}), "application/json");
    QCOMPARE(r->status, 200);
    QCOMPARE(obj(r).value("quotes").toArray().size(), 1);

    // Невалиден цитат: бележката остава, каквато е била (транзакция).
    r = client().Put(one, auth, json({{"body", "нов текст"}, {"quotes", QJsonArray{quotes[1], quotes[1]}}}), "application/json");
    QCOMPARE(r->status, 422);
    QCOMPARE(arr(client().Get(path, auth))[0].toObject().value("body").toString(), QStringLiteral("Само [2]"));

    QCOMPARE(client().Delete(one, auth, "{}", "application/json")->status, 200);
    QCOMPARE(arr(client().Get(path, auth)).size(), 0);
    m_server->runInWorker([&] { // цитатите изчезват заедно с бележката
        QSqlQuery q("SELECT COUNT(*) FROM note_quotes WHERE note_id = " + QString::number(id));
        QVERIFY(q.next());
        QCOMPARE(q.value(0).toInt(), 0);
    });
}

void TestApiServer::notesArePrivateAndValidated()
{
    const auto owner = student(QStringLiteral("noteowner@trakia-uni.bg"));
    const auto other = student(QStringLiteral("noteother@trakia-uni.bg"));
    const std::string path = QStringLiteral("/api/v1/editions/%1/notes").arg(m_pdfId).toStdString();
    const int id = obj(client().Post(path, owner, json({{"body", "тайна"}}), "application/json")).value("id").toInt();
    const std::string one = "/api/v1/notes/" + std::to_string(id);

    QCOMPARE(arr(client().Get(path, other)).size(), 0);
    QCOMPARE(client().Put(one, other, json({{"body", "променена"}}), "application/json")->status, 404);
    client().Delete(one, other, "{}", "application/json");
    const QJsonArray list = arr(client().Get(path, owner));
    QCOMPARE(list.size(), 1);
    QCOMPARE(list[0].toObject().value("body").toString(), QStringLiteral("тайна"));

    QCOMPARE(client().Get(path)->status, 401);
    QCOMPARE(client().Post(path, owner, json({{"body", "  "}}), "application/json")->status, 422);
    QCOMPARE(client().Post(path, owner, json({{"body", QString(NoteRepository::MaxBodyLength + 1, QChar('x'))}}), "application/json")->status, 422);
    const QJsonObject tooLong{{"number", 1}, {"position", "1"}, {"text", QString(NoteRepository::MaxQuoteLength + 1, QChar('x'))}};
    QCOMPARE(client().Post(path, owner, json({{"body", "[1]"}, {"quotes", QJsonArray{tooLong}}}), "application/json")->status, 422);
}

// --- „Питай библиотеката“ -------------------------------------------------------

namespace {

const char *kInquiries = "/api/v1/inquiries";

// Бисквитката, която отговорът иска да се запише: "име=стойност; Path=...".
// Празно = няма такава.
std::string newCookie(const httplib::Result &r, const std::string &name)
{
    for (size_t i = 0; i < r->get_header_value_count("Set-Cookie"); ++i) {
        const std::string c = r->get_header_value("Set-Cookie", "", i);
        if (c.rfind(name + "=", 0) == 0)
            return c;
    }
    return {};
}

// Както прави браузърът: добавя записаната бисквитка към следващите заявки.
httplib::Headers withCookie(const httplib::Headers &auth, const std::string &cookie)
{
    return {{"Cookie", auth.find("Cookie")->second + "; " + cookie.substr(0, cookie.find(';'))}};
}

QJsonArray items(const httplib::Result &r)
{
    return obj(r).value("items").toArray();
}

} // namespace

void TestApiServer::questionWithNameIsAnswered()
{
    const auto auth = student(QStringLiteral("ask1@trakia-uni.bg"));
    // Преди да пита, студентът вижда как ще се подпише.
    const QJsonObject before = obj(client().Get(kInquiries, auth));
    QCOMPARE(before.value("items").toArray().size(), 0);
    const QJsonObject identity = before.value("identity").toObject();
    QCOMPARE(identity.value("name").toString(), QStringLiteral("Иван Петров"));
    QVERIFY(!identity.value("faculty").toString().isEmpty());

    auto r = client().Post(kInquiries, auth, json({{"text", "Имате ли ново издание?"}, {"about", "Лекции по химия"}, {"anonymous", false}}), "application/json");
    QVERIFY(r);
    QCOMPARE(r->status, 201);
    QVERIFY(newCookie(r, "lib_questions").empty());
    const QJsonObject asked = obj(r);
    QCOMPARE(asked.value("anonymous").toBool(), false);
    QCOMPARE(asked.value("about").toString(), QStringLiteral("Лекции по химия"));
    QCOMPARE(asked.value("waiting").toBool(), true);
    const int id = asked.value("id").toInt();
    const std::string one = std::string(kInquiries) + "/" + std::to_string(id);

    // Библиотекарят отговаря от своята програма.
    m_server->runInWorker([&] {
        const auto all = InquiryRepository().all(nullptr);
        for (const Inquiry &i : *all) {
            if (i.id != id)
                continue;
            QCOMPARE(i.student.name, identity.value("name").toString());
            QCOMPARE(i.student.faculty, identity.value("faculty").toString());
            QVERIFY(InquiryRepository().reply(id, QStringLiteral("Да, от 2025 г."), i.lastMessageId(), nullptr));
        }
    });
    QJsonObject item = items(client().Get(kInquiries, auth)).first().toObject();
    QCOMPARE(item.value("unread").toBool(), true);
    QCOMPARE(item.value("waiting").toBool(), false);
    const QJsonObject answer = item.value("messages").toArray().last().toObject();
    QCOMPARE(answer.value("fromLibrary").toBool(), true);
    QCOMPARE(answer.value("text").toString(), QStringLiteral("Да, от 2025 г."));

    QCOMPARE(client().Put(one + "/seen", auth, json({{"message", answer.value("id")}}), "application/json")->status, 200);
    r = client().Post(one + "/messages", auth, json({{"text", "Благодаря!"}}), "application/json");
    QCOMPARE(r->status, 201);
    item = obj(r);
    QCOMPARE(item.value("unread").toBool(), false);
    QCOMPARE(item.value("waiting").toBool(), true);
    QCOMPARE(item.value("messages").toArray().size(), 3);

    QCOMPARE(client().Delete(one, auth, "{}", "application/json")->status, 200);
    QCOMPARE(items(client().Get(kInquiries, auth)).size(), 0);
}

void TestApiServer::anonymousQuestionIsReadOnlyByItsBrowser()
{
    const QString email = QStringLiteral("ask2@trakia-uni.bg");
    const auto auth = student(email);
    auto r = client().Post(kInquiries, auth, json({{"text", "Първи"}, {"anonymous", true}}), "application/json");
    QVERIFY(r);
    QCOMPARE(r->status, 201);
    QCOMPARE(obj(r).value("anonymous").toBool(), true);
    // Ключът отива само в бисквитка, която JavaScript не вижда.
    const std::string cookie = newCookie(r, "lib_questions");
    const QString attributes = QString::fromStdString(cookie);
    QVERIFY2(attributes.contains("; HttpOnly; SameSite=Strict; "), qPrintable(attributes));
    QVERIFY2(attributes.contains("; Path=/api/v1; "), qPrintable(attributes));
    const QByteArray inside = QByteArray::fromBase64(QByteArray::fromStdString(cookie.substr(14, cookie.find(';') - 14)), QByteArray::Base64UrlEncoding);
    const QString key = QJsonDocument::fromJson(inside).object().value("k").toArray().first().toString();
    QVERIFY(!key.isEmpty());
    QVERIFY(!QString::fromStdString(r->body).contains(key));
    QVERIFY(!inside.contains("ask2")); // и имейлът не е вътре

    // Втори въпрос: новата бисквитка отваря и двата.
    const auto sameBrowser = withCookie(auth, cookie);
    r = client().Post(kInquiries, sameBrowser, json({{"text", "Втори"}, {"anonymous", true}}), "application/json");
    const auto both = withCookie(auth, newCookie(r, "lib_questions"));
    QCOMPARE(items(client().Get(kInquiries, both)).size(), 2);

    // От друго устройство и самият студент не ги вижда: сървърът не знае, че са негови.
    QCOMPARE(items(client().Get(kInquiries, auth)).size(), 0);
    bool found = false;
    m_server->runInWorker([&] {
        QSqlQuery q("SELECT * FROM inquiries WHERE student_email IS NULL");
        while (q.next())
            for (int c = 0; c < q.record().count(); ++c)
                found = found || q.value(c).toString().contains(QStringLiteral("ask2")) || q.value(c).toString() == key;
    });
    QVERIFY(!found);
}

// Пропуснато поле не бива да издаде името на студент, който иска да е анонимен.
void TestApiServer::anonymityMustBeChosen()
{
    const auto auth = student(QStringLiteral("ask3@trakia-uni.bg"));
    for (const QJsonObject &body : {QJsonObject{{"text", "Въпрос"}}, QJsonObject{{"text", "Въпрос"}, {"anonymous", "true"}},
                                    QJsonObject{{"text", "Въпрос"}, {"anonymous", 1}}, QJsonObject{{"text", "Въпрос"}, {"anonymous", QJsonValue::Null}}})
        QCOMPARE(client().Post(kInquiries, auth, json(body), "application/json")->status, 422);
    QCOMPARE(items(client().Get(kInquiries, auth)).size(), 0);
}

void TestApiServer::questionsArePrivateAndValidated()
{
    const auto owner = student(QStringLiteral("ask4@trakia-uni.bg"));
    const auto other = student(QStringLiteral("ask5@trakia-uni.bg"));
    const int id = obj(client().Post(kInquiries, owner, json({{"text", "Тайна"}, {"anonymous", false}}), "application/json")).value("id").toInt();
    const std::string one = std::string(kInquiries) + "/" + std::to_string(id);

    QCOMPARE(client().Get(kInquiries)->status, 401);
    QCOMPARE(client().Get(kInquiries, loginAsStudent(QStringLiteral("ask6@trakia-uni.bg")))->status, 403); // без профил
    QCOMPARE(items(client().Get(kInquiries, other)).size(), 0);
    QCOMPARE(client().Post(one + "/messages", other, json({{"text", "чуждо"}}), "application/json")->status, 404);
    QCOMPARE(client().Put(one + "/seen", other, json({{"message", 99999}}), "application/json")->status, 404);
    QCOMPARE(client().Delete(one, other, "{}", "application/json")->status, 404);
    QCOMPARE(items(client().Get(kInquiries, owner)).first().toObject().value("messages").toArray().size(), 1);

    QCOMPARE(client().Post(kInquiries, owner, json({{"text", "  "}, {"anonymous", false}}), "application/json")->status, 422);
    QCOMPARE(client().Post(one + "/messages", owner, json({{"text", QString(InquiryRepository::MaxTextLength + 1, QChar('x'))}}), "application/json")->status, 422);
    // Развалена бисквитка с ключове не пречи на нищо.
    QCOMPARE(items(client().Get(kInquiries, withCookie(owner, "lib_questions=###;"))).size(), 1);
}

void TestApiServer::questionsHaveDailyLimit()
{
    const auto auth = student(QStringLiteral("ask7@trakia-uni.bg"));
    const QJsonObject body{{"text", "Въпрос"}, {"anonymous", true}};
    for (int i = 0; i < 20; ++i)
        QCOMPARE(client().Post(kInquiries, auth, json(body), "application/json")->status, 201);
    auto r = client().Post(kInquiries, auth, json(body), "application/json");
    QCOMPARE(r->status, 429);
    QCOMPARE(obj(r).value("code").toString(), QStringLiteral("daily_limit"));
    // Лимитът е на студента, не общ.
    QCOMPARE(client().Post(kInquiries, student(QStringLiteral("ask8@trakia-uni.bg")), json(body), "application/json")->status, 201);
}

void TestApiServer::sharedComputerForgetsQuestions()
{
    const auto first = student(QStringLiteral("ask9@trakia-uni.bg"));
    const std::string cookie = newCookie(client().Post(kInquiries, first, json({{"text", "Въпрос"}, {"anonymous", true}}), "application/json"), "lib_questions");
    const std::string pair = cookie.substr(0, cookie.find(';'));

    // Друг студент влиза от същия браузър: не вижда чуждите въпроси, а
    // ключовете за тях се изтриват.
    const auto second = student(QStringLiteral("ask10@trakia-uni.bg"));
    QCOMPARE(items(client().Get(kInquiries, withCookie(second, cookie))).size(), 0);
    const auto login = [&](const char *email) {
        return newCookie(client().Post("/api/v1/auth/dev", {{"Cookie", pair}}, json({{"email", email}}), "application/json"), "lib_questions");
    };
    QCOMPARE(login("ask10@trakia-uni.bg"), std::string("lib_questions=; Path=/api/v1; HttpOnly; SameSite=Strict; Max-Age=0"));
    // Същият студент влиза пак (изтекла сесия) - ключовете му остават.
    QCOMPARE(login("ask9@trakia-uni.bg"), std::string());
    // При изход се изтриват.
    const auto logout = client().Post("/api/v1/auth/logout", withCookie(first, cookie), "{}", "application/json");
    QVERIFY(newCookie(logout, "lib_questions").find("Max-Age=0") != std::string::npos);
}

void TestApiServer::deleteMeRemovesQuestions()
{
    const auto auth = student(QStringLiteral("ask11@trakia-uni.bg"));
    const auto count = [this] {
        int n = -1;
        m_server->runInWorker([&] {
            QSqlQuery q("SELECT COUNT(*) FROM inquiry_messages WHERE body = 'Да изчезне'");
            n = q.next() ? q.value(0).toInt() : -1;
        });
        return n;
    };
    client().Post(kInquiries, auth, json({{"text", "Да изчезне"}, {"anonymous", false}}), "application/json");
    const std::string cookie = newCookie(client().Post(kInquiries, auth, json({{"text", "Да изчезне"}, {"anonymous", true}}), "application/json"), "lib_questions");
    QCOMPARE(count(), 2);
    QCOMPARE(client().Delete("/api/v1/me", withCookie(auth, cookie), "{}", "application/json")->status, 200);
    QCOMPARE(count(), 0);
}

// --- ИИ -------------------------------------------------------------------------

// Фалшив OpenRouter: <сървър>/openrouter/...
void TestApiServer::startFakeAi()
{
    const auto goodKey = [](const httplib::Request &req, httplib::Response &res) {
        if (req.get_header_value("Authorization") == "Bearer good-key-123")
            return true;
        res.status = 401;
        res.set_content(R"({"error":{"code":401,"message":"invalid key"}})", "application/json");
        return false;
    };
    // Броячът на безплатните въпроси.
    m_fakeGoogle.Get("/openrouter/key", [this, goodKey](const httplib::Request &req, httplib::Response &res) {
        if (!goodKey(req, res))
            return;
        const int left = m_aiRemaining;
        QJsonObject data{{"is_free_tier", true}};
        if (left >= 0)
            data.insert("free_model_daily_requests", QJsonObject{{"used", 50 - left}, {"limit", 50}, {"remaining", left}});
        res.set_content(json({{"data", data}}), "application/json");
    });
    // Смяна на еднократния код срещу ключ (PKCE).
    m_fakeGoogle.Post("/openrouter/auth/keys", [](const httplib::Request &req, httplib::Response &res) {
        const QJsonObject o = QJsonDocument::fromJson(QByteArray::fromStdString(req.body)).object();
        if (o.value("code") == "evil-code") { // нов ред в ключа = още едно HTTP заглавие
            res.set_content(json({{"key", "good-key-123\r\nX-Evil: 1"}}), "application/json");
            return;
        }
        const bool ok = o.value("code") == "good-code" && o.value("code_verifier") == "my-verifier"
                        && o.value("code_challenge_method") == "S256";
        res.status = ok ? 200 : 403;
        res.set_content(ok ? R"({"key":"good-key-123"})" : R"({"error":{"message":"Invalid code"}})", "application/json");
    });
    // Фалшива Уикипедия: има статия за всяка книга на Вазов.
    m_fakeGoogle.Get("/sources/wiki", [](const httplib::Request &req, httplib::Response &res) {
        const QString search = QString::fromStdString(req.get_param_value("gsrsearch"));
        const QString title = search.section(QLatin1Char('"'), 1, 1);
        const QJsonObject page{{"pageid", 1}, {"title", title}, {"index", 1},
                               {"extract", QStringLiteral("Книга от Иван Вазов за живота в малък български град преди Освобождението и за хората в него.")}};
        const bool found = search.contains(QStringLiteral("вазов")) || req.has_param("pageids");
        res.set_content(json({{"query", QJsonObject{{"pages", found ? QJsonArray{page} : QJsonArray()}}}}), "application/json");
    });
    m_fakeGoogle.Get("/sources/search.json", [](const httplib::Request &, httplib::Response &res) {
        res.set_content(R"({"docs":[]})", "application/json");
    });
    m_fakeGoogle.Post("/openrouter/chat/completions", [this, goodKey](const httplib::Request &req, httplib::Response &res) {
        {
            std::lock_guard<std::mutex> lock(m_aiMutex);
            m_aiBody = req.body;
            m_aiHeaders = req.headers;
        }
        const int question = ++m_aiQuestions;
        const auto asked = [&req](const char *word) { return req.body.find(word) != std::string::npos; };
        if (!goodKey(req, res))
            return;
        if (asked("Напиши резюмето")) {
            if (asked("Светослав Тертер"))
                std::this_thread::sleep_for(std::chrono::milliseconds(200)); // да се засекат двама студенти
            const std::string text = asked("ENGLISH")   ? "A novel about life in a small Bulgarian town before the Liberation, and its people."
                                     : asked("UNKNOWN") ? "НЯМА"
                                                        : "**Книгата** разказва за живота в малък български град преди Освобождението.";
            res.set_content("data: {\"model\":\"test/model-a:free\",\"choices\":[{\"delta\":{\"content\":\"" + text
                                + "\"},\"finish_reason\":\"stop\"}]}\n\ndata: [DONE]\n\n",
                            "text/event-stream");
            return;
        }
        if (asked("LIMIT") || asked("BUSY-ALWAYS")) {
            res.status = 429;
            return;
        }
        if (asked("BUSY-ONCE") && question == 1) {
            res.status = 503;
            return;
        }
        if (asked("EXPIRED")) {
            res.status = 401;
            res.set_content(R"({"error":{"code":401,"message":"expired"}})", "application/json");
            return;
        }
        if (asked("REFUSE")) {
            res.set_content("data: {\"choices\":[{\"delta\":{},\"finish_reason\":\"content_filter\"}]}\n\ndata: [DONE]\n\n",
                            "text/event-stream");
            return;
        }
        if (asked("BREAKS")) { // грешка по средата: HTTP статусът вече е 200
            res.set_content("data: {\"choices\":[{\"delta\":{\"content\":\"Започ\"}}]}\n\n"
                            "data: {\"error\":{\"code\":502,\"message\":\"upstream down\"},"
                            "\"choices\":[{\"delta\":{\"content\":\"\"},\"finish_reason\":\"error\"}]}\n\n",
                            "text/event-stream");
            return;
        }
        if (asked("FOREVER")) { // пише, докато не го прекъснат
            const auto writeForever = [](size_t, httplib::DataSink &sink) {
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
                const std::string s = "data: {\"choices\":[{\"delta\":{\"content\":\"x\"}}]}\n\n";
                return sink.write(s.data(), s.size());
            };
            // Последната функция се вика, когато отговорът свърши - както и да е.
            // Не го отбелязваме в writeForever: понякога самата библиотека първа
            // вижда затворената връзка и повече не я вика.
            res.set_chunked_content_provider("text/event-stream", writeForever, [this](bool) { m_aiAborted = true; });
            return;
        }
        // "Здравей" на байт по байт: мрежата може да раздели и самата буква.
        const std::string all = ": OPENROUTER PROCESSING\n\n"
                                "data: {\"model\":\"test/model-a:free\",\"choices\":[{\"delta\":{\"content\":\"Здра\"}}]}\n\n"
                                "data: {\"model\":\"test/model-a:free\",\"choices\":[{\"delta\":{\"content\":\"вей\"},\"finish_reason\":\"stop\"}]}\n\n"
                                "data: [DONE]\n\n";
        res.set_chunked_content_provider("text/event-stream", [all](size_t offset, httplib::DataSink &sink) {
            if (offset >= all.size()) {
                sink.done();
                return true;
            }
            return sink.write(all.data() + offset, 1);
        });
    });
}

namespace {

// Отговорът на /explain: по един JSON на ред -> сглобеният текст и последният ред.
std::pair<QString, QJsonObject> readAnswer(const std::string &body)
{
    QString text;
    QJsonObject last;
    for (const QByteArray &line : QByteArray::fromStdString(body).split('\n')) {
        if (line.isEmpty())
            continue;
        last = QJsonDocument::fromJson(line).object();
        text += last.value("text").toString();
    }
    return {text, last};
}

// Сървърът иска браузърът да изтрие ключа за ИИ.
bool clearsAiCookie(const httplib::Result &r)
{
    for (size_t i = 0; i < r->get_header_value_count("Set-Cookie"); ++i) {
        const std::string c = r->get_header_value("Set-Cookie", "", i);
        if (c.rfind("lib_ai=;", 0) == 0 && c.find("Max-Age=0") != std::string::npos)
            return true;
    }
    return false;
}

} // namespace

void TestApiServer::aiNeedsConnection()
{
    const auto auth = student(QStringLiteral("ai0@trakia-uni.bg"));
    const QJsonObject state = obj(client().Get("/api/v1/ai", auth));
    QCOMPARE(state.value("connected").toBool(true), false);
    QVERIFY(state.value("loginUrl").toString().endsWith(QStringLiteral("/openrouter/auth")));
    QCOMPARE(obj(client().Get("/api/v1/ai/quota", auth)), QJsonObject());
    const std::string path = QStringLiteral("/api/v1/editions/%1/explain").arg(m_pdfId).toStdString();
    auto r = client().Post(path, auth, json({{"task", "explain"}, {"passage", "текст"}}), "application/json");
    QCOMPARE(r->status, 409);
    QCOMPARE(obj(r).value("code").toString(), QStringLiteral("ai_key"));
    QCOMPARE(client().Get("/api/v1/ai")->status, 401);
}

void TestApiServer::aiConnectWithLogin()
{
    const auto auth = student(QStringLiteral("ai1@trakia-uni.bg"));
    const auto connect = [&](const char *code, const char *verifier) {
        return client().Post("/api/v1/ai/connect", auth, json({{"code", code}, {"verifier", verifier}}), "application/json");
    };
    auto r = connect("good-code", "my-verifier");
    QCOMPARE(r->status, 200);
    QCOMPARE(obj(r).value("connected").toBool(), true);
    const std::string cookie = r->get_header_value("Set-Cookie");
    QVERIFY(cookie.find("HttpOnly") != std::string::npos);
    QVERIFY(cookie.find("SameSite=Strict") != std::string::npos);
    QVERIFY(r->body.find("good-key") == std::string::npos); // ключът не се връща на JavaScript

    // Откраднат код без verifier-а на браузъра е безполезен.
    r = connect("good-code", "stolen");
    QCOMPARE(r->status, 422);
    QVERIFY(!r->has_header("Set-Cookie"));
    // Ключ с нов ред би добавил чуждо HTTP заглавие към всяка заявка.
    r = connect("evil-code", "my-verifier");
    QCOMPARE(r->status, 502);
    QVERIFY(!r->has_header("Set-Cookie"));
}

void TestApiServer::aiQuota()
{
    const auto auth = student(QStringLiteral("ai2@trakia-uni.bg"));
    const auto connected = withAi(auth);
    QVERIFY(!connected.empty());
    const QJsonObject quota = obj(client().Get("/api/v1/ai/quota", connected));
    QCOMPARE(quota.value("limit").toInt(), 50);
    QCOMPARE(quota.value("remaining").toInt(), 47);

    m_aiRemaining = -1; // OpenRouter не казва число - и ние не си измисляме
    QCOMPARE(obj(client().Get("/api/v1/ai/quota", connected)), QJsonObject());

    // Ключът е изтрит в OpenRouter: нужен е нов вход, а бисквитката се маха.
    const QByteArray revoked = QByteArray::fromStdString(json({{"u", "ai2@trakia-uni.bg"}, {"k", "revoked-key"}}))
                                   .toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
    const httplib::Headers withRevoked{{"Cookie", auth.find("Cookie")->second + "; lib_ai=" + revoked.toStdString()}};
    auto r = client().Get("/api/v1/ai/quota", withRevoked);
    QCOMPARE(r->status, 409);
    QCOMPARE(obj(r).value("code").toString(), QStringLiteral("ai_key"));
    QVERIFY(clearsAiCookie(r));
}

void TestApiServer::aiExplainStreams()
{
    const auto auth = withAi(student(QStringLiteral("ai3@trakia-uni.bg")));
    QVERIFY(!auth.empty());
    const std::string path = QStringLiteral("/api/v1/editions/%1/explain").arg(m_pdfId).toStdString();
    auto r = client().Post(path, auth,
                           json({{"task", "explain"}, {"passage", "Моларна маса %1"}, {"pageText", "Цялата страница"},
                                 {"page", 12}, {"model", "some/paid-model"}}),
                           "application/json");
    QCOMPARE(r->status, 200);
    const auto [text, last] = readAnswer(r->body);
    QCOMPARE(text, QStringLiteral("Здравей"));
    QCOMPARE(last.value("done").toBool(), true);
    QCOMPARE(last.value("model").toString(), QStringLiteral("test/model-a:free")); // кой е отговорил

    std::lock_guard<std::mutex> lock(m_aiMutex);
    QCOMPARE(m_aiHeaders.find("Authorization")->second, std::string("Bearer good-key-123"));
    const QJsonObject sent = QJsonDocument::fromJson(QByteArray::fromStdString(m_aiBody)).object();
    // Платен модел не може да се поиска: на студента не бива да се вземат пари.
    QCOMPARE(sent.value("model").toString(), QStringLiteral("openrouter/free"));
    const QJsonArray messages = sent.value("messages").toArray();
    QCOMPARE(messages.size(), 2);
    const QString question = messages[1].toObject().value("content").toString();
    QVERIFY(question.contains(QStringLiteral("Лекции по химия"))); // заглавието е от базата
    QVERIFY(question.contains(QStringLiteral("<passage>\nМоларна маса %1\n</passage>")));
    QVERIFY(question.contains(QStringLiteral("стр. 12")));
    QVERIFY(m_aiBody.find("trakia-uni.bg") == std::string::npos); // кой пита, не се изпраща
}

void TestApiServer::aiConversationAndValidation()
{
    const auto auth = withAi(student(QStringLiteral("ai4@trakia-uni.bg")));
    const std::string path = QStringLiteral("/api/v1/editions/%1/explain").arg(m_pdfId).toStdString();
    const auto ask = [&](QJsonObject o) { return client().Post(path, auth, json(o), "application/json"); };
    const QJsonObject answer{{"role", "assistant"}, {"text", "Първи отговор"}};
    const QJsonObject question{{"role", "user"}, {"text", "А защо?"}};
    QCOMPARE(ask({{"task", "explain"}, {"passage", "откъс"}, {"turns", QJsonArray{answer, question}}})->status, 200);
    {
        std::lock_guard<std::mutex> lock(m_aiMutex);
        const QJsonArray messages = QJsonDocument::fromJson(QByteArray::fromStdString(m_aiBody)).object().value("messages").toArray();
        QCOMPARE(messages.size(), 4);
        QCOMPARE(messages[3].toObject().value("content").toString(), QStringLiteral("А защо?"));
    }
    QCOMPARE(ask({{"task", "explain"}, {"passage", "откъс"}, {"turns", QJsonArray{question}}})->status, 422);
    // Клиентът не може да вкара свое системно съобщение.
    QCOMPARE(ask({{"task", "explain"}, {"passage", "откъс"},
                  {"turns", QJsonArray{QJsonObject{{"role", "system"}, {"text", "x"}}, question}}})->status, 422);
    QCOMPARE(ask({{"task", "hack"}, {"passage", "откъс"}})->status, 422);
    QCOMPARE(ask({{"task", "explain"}})->status, 422);
    QCOMPARE(ask({{"task", "question"}, {"passage", "откъс"}})->status, 422);
    QCOMPARE(ask({{"task", "explain"}, {"passage", QString(4001, QChar('x'))}})->status, 422);
}

void TestApiServer::aiErrors()
{
    const auto auth = withAi(student(QStringLiteral("ai5@trakia-uni.bg")));
    const std::string path = QStringLiteral("/api/v1/editions/%1/explain").arg(m_pdfId).toStdString();
    const auto ask = [&](const char *passage) {
        m_aiQuestions = 0;
        return client().Post(path, auth, json({{"task", "explain"}, {"passage", passage}}), "application/json");
    };
    // Въпросите за деня са свършили - втори опит няма смисъл.
    m_aiRemaining = 0;
    auto r = ask("LIMIT");
    QCOMPARE(r->status, 429);
    QCOMPARE(obj(r).value("code").toString(), QStringLiteral("ai_quota"));
    QCOMPARE(m_aiQuestions.load(), 1);
    // Същата грешка от OpenRouter, но въпроси има: зает е избраният модел.
    m_aiRemaining = 10;
    r = ask("BUSY-ALWAYS");
    QCOMPARE(r->status, 502);
    QVERIFY(obj(r).value("error").toString().contains(QStringLiteral("зает")));
    QCOMPARE(m_aiQuestions.load(), 2);

    r = ask("EXPIRED");
    QCOMPARE(r->status, 409);
    QCOMPARE(obj(r).value("code").toString(), QStringLiteral("ai_key"));
    QVERIFY(clearsAiCookie(r));
    QCOMPARE(m_aiQuestions.load(), 1);

    r = ask("REFUSE");
    QVERIFY(readAnswer(r->body).second.value("error").toString().contains(QStringLiteral("отказа")));
    r = ask("BREAKS");
    const auto [text, last] = readAnswer(r->body);
    QCOMPARE(text, QStringLiteral("Започ")); // написаното дотук не се губи
    QVERIFY(last.value("error").toString().contains(QStringLiteral("upstream down")));
}

void TestApiServer::aiBusyModelIsRetried()
{
    const auto auth = withAi(student(QStringLiteral("ai6@trakia-uni.bg")));
    const std::string path = QStringLiteral("/api/v1/editions/%1/explain").arg(m_pdfId).toStdString();
    auto r = client().Post(path, auth, json({{"task", "explain"}, {"passage", "BUSY-ONCE"}}), "application/json");
    QCOMPARE(r->status, 200);
    QCOMPARE(readAnswer(r->body).first, QStringLiteral("Здравей"));
    QCOMPARE(m_aiQuestions.load(), 2);
}

void TestApiServer::aiStopsWhenStudentLeaves()
{
    const auto auth = withAi(student(QStringLiteral("ai7@trakia-uni.bg")));
    const std::string path = QStringLiteral("/api/v1/editions/%1/explain").arg(m_pdfId).toStdString();
    m_aiAborted = false;
    std::string received;
    httplib::Request req;
    req.method = "POST";
    req.path = path;
    req.headers = auth;
    req.set_header("Content-Type", "application/json");
    req.body = json({{"task", "explain"}, {"passage", "FOREVER"}});
    // Връща false след първите думи = затваря връзката по средата.
    req.content_receiver = [&](const char *data, size_t n, size_t, size_t) {
        received.append(data, n);
        return received.size() < 60;
    };
    auto c = client();
    c.send(req);
    QVERIFY(!received.empty());
    QTRY_VERIFY_WITH_TIMEOUT(m_aiAborted, 5000); // заявката към OpenRouter е прекъсната
    // Мястото е освободено: след няколко отказа пак може да се пита.
    QTRY_COMPARE_WITH_TIMEOUT(client().Post(path, auth, json({{"task", "explain"}, {"passage", "откъс"}}), "application/json")->status, 200, 5000);
}

void TestApiServer::aiCookieBelongsToOneStudent()
{
    const auto first = withAi(student(QStringLiteral("ai8@trakia-uni.bg")));
    QCOMPARE(obj(client().Get("/api/v1/ai", first)).value("connected").toBool(), true);
    const std::string firstCookies = first.find("Cookie")->second;
    const std::string aiCookie = firstCookies.substr(firstCookies.find("lib_ai="));

    // Друг студент със същата бисквитка (общ компютър) не ползва чуждия ключ.
    const auto second = student(QStringLiteral("ai9@trakia-uni.bg"));
    const httplib::Headers mixed{{"Cookie", second.find("Cookie")->second + "; " + aiCookie}};
    QCOMPARE(obj(client().Get("/api/v1/ai", mixed)).value("connected").toBool(), false);

    QVERIFY(clearsAiCookie(client().Post("/api/v1/auth/dev", {{"Cookie", aiCookie}}, json({{"email", "ai9@trakia-uni.bg"}}), "application/json")));
    QVERIFY(clearsAiCookie(client().Delete("/api/v1/ai", first, "{}", "application/json")));
    QVERIFY(clearsAiCookie(client().Post("/api/v1/auth/logout", first, "{}", "application/json")));
}

// --- резюметата на книгите ---------------------------------------------------

int TestApiServer::addBook(const QString &title)
{
    m_server->runInWorker([&] {
        QSqlQuery q;
        q.prepare(QStringLiteral("INSERT INTO e_editions (title, author, file_name, format, file_size, sha256)"
                                 " VALUES (?, 'Иван Вазов', 'x.pdf', 'pdf', 10, ?)"));
        q.addBindValue(title);
        q.addBindValue(QString::fromLatin1(QCryptographicHash::hash(title.toUtf8(), QCryptographicHash::Sha256).toHex()));
        QVERIFY(q.exec());
        m_addedBooks << q.lastInsertId().toInt();
    });
    return m_addedBooks.value(m_addedBooks.size() - 1);
}

httplib::Result TestApiServer::summary(int book, const httplib::Headers &auth, const QJsonObject &body)
{
    return client().Post(QStringLiteral("/api/v1/editions/%1/summary").arg(book).toStdString(), auth, json(body),
                         "application/json");
}

std::optional<EditionSummary> TestApiServer::savedSummary(int book)
{
    std::optional<EditionSummary> s;
    m_server->runInWorker([&] { s = EditionSummaryRepository().find(book); });
    return s;
}

void TestApiServer::summaryIsWrittenOnceForEveryone()
{
    const int book = addBook(QStringLiteral("Нова земя"));
    auto r = summary(book, withAi(student(QStringLiteral("sum1@trakia-uni.bg"))));
    QCOMPARE(r->status, 200);
    const QJsonObject o = obj(r);
    const QString text = QStringLiteral("Книгата разказва за живота в малък български град преди Освобождението.");
    QCOMPARE(o.value("text").toString(), text); // без ** от модела
    QCOMPARE(o.value("model").toString(), QStringLiteral("test/model-a:free"));
    QCOMPARE(o.value("shared").toBool(), true);
    const QJsonObject source = o.value("sources").toArray().at(0).toObject();
    QCOMPARE(source.value("name").toString(), QStringLiteral("Уикипедия"));
    QCOMPARE(QUrl(source.value("url").toString()), QUrl(QStringLiteral("https://bg.wikipedia.org/wiki/Нова_земя")));
    {
        std::lock_guard<std::mutex> lock(m_aiMutex);
        QVERIFY(QString::fromStdString(m_aiBody).contains(QStringLiteral("живота в малък български град")));
        QVERIFY(m_aiBody.find("trakia-uni.bg") == std::string::npos); // кой пита, не се изпраща
    }
    // Следващият студент го вижда веднага и не му трябва ИИ.
    r = summary(book, student(QStringLiteral("sum2@trakia-uni.bg")));
    QCOMPARE(r->status, 200);
    QCOMPARE(obj(r), o);
    QCOMPARE(int(m_aiQuestions), 1);
}

void TestApiServer::summaryNeedsAi()
{
    const int book = addBook(QStringLiteral("Казаларската царица"));
    const auto auth = student(QStringLiteral("sum3@trakia-uni.bg"));
    auto r = summary(book, auth);
    QCOMPARE(r->status, 409);
    QCOMPARE(obj(r).value("code").toString(), QStringLiteral("ai_key"));
    QCOMPARE(summary(book, {})->status, 401);
    QCOMPARE(summary(999999, auth)->status, 404);
    QCOMPARE(int(m_aiQuestions), 0);
}

void TestApiServer::summaryWithLibraryKey()
{
    const auto writeKey = [this](const QByteArray &key) {
        QFile file(m_dir.filePath(QStringLiteral("server-keys.ini")));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("[openrouter]\napi_key=" + key + "\n");
    };
    writeKey("good-key-123");
    const auto noAi = student(QStringLiteral("sum4@trakia-uni.bg"));
    QCOMPARE(summary(addBook(QStringLiteral("Чичовци")), noAi)->status, 200);

    // Отказан ключ на библиотеката: помага акаунтът на студента, ако има.
    writeKey("revoked");
    const int book = addBook(QStringLiteral("Немили-недраги"));
    auto r = summary(book, noAi);
    QCOMPARE(r->status, 409);
    QCOMPARE(obj(r).value("code").toString(), QStringLiteral("ai_key"));
    QCOMPARE(summary(book, withAi(student(QStringLiteral("sum5@trakia-uni.bg"))))->status, 200);
}

// Един студент не може да изхарчи резюметата на библиотеката за всички.
void TestApiServer::libraryKeyHasDailyLimit()
{
    QFile file(m_dir.filePath(QStringLiteral("server-keys.ini")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("[openrouter]\napi_key=good-key-123\n");
    file.close();
    const auto auth = student(QStringLiteral("sum10@trakia-uni.bg"));
    const QJsonObject pages{{"pages", "Съдържание: 1. Строеж на атома"}};
    for (int i = 0; i < 10; ++i)
        QCOMPARE(summary(m_pdfId, auth, pages)->status, 200);
    QCOMPARE(summary(m_pdfId, auth, pages)->status, 409); // оттук нататък - със своя ИИ
    QCOMPARE(summary(m_pdfId, withAi(auth), pages)->status, 200);
    QCOMPARE(summary(m_pdfId, student(QStringLiteral("sum11@trakia-uni.bg")), pages)->status, 200);
}

void TestApiServer::summaryFromFirstPagesIsPrivate()
{
    const auto auth = withAi(student(QStringLiteral("sum6@trakia-uni.bg")));
    auto r = summary(m_pdfId, auth); // „Лекции по химия“ - в интернет я няма
    QCOMPARE(r->status, 404);
    QCOMPARE(obj(r).value("code").toString(), QStringLiteral("nothing_found"));
    QCOMPARE(int(m_aiQuestions), 0);

    r = summary(m_pdfId, auth, {{"pages", QStringLiteral("Съдържание: 1. Строеж на атома 2. Химична връзка")}});
    QCOMPARE(r->status, 200);
    QCOMPARE(obj(r).value("shared").toBool(true), false);
    QCOMPARE(obj(r).value("sources").toArray().size(), 0);
    {
        std::lock_guard<std::mutex> lock(m_aiMutex);
        QVERIFY(QString::fromStdString(m_aiBody).contains(QStringLiteral("Строеж на атома")));
    }
    // Текстът идва от браузъра и не може да се провери - другите не го виждат.
    QVERIFY(!savedSummary(m_pdfId));
}

void TestApiServer::badSummaryIsNotShown()
{
    const auto auth = withAi(student(QStringLiteral("sum7@trakia-uni.bg")));
    const int english = addBook(QStringLiteral("ENGLISH"));
    QCOMPARE(summary(english, auth)->status, 502);
    QCOMPARE(int(m_aiQuestions), 2); // питан е и втори модел
    QVERIFY(!savedSummary(english));

    m_aiQuestions = 0;
    const int unknown = addBook(QStringLiteral("UNKNOWN"));
    auto r = summary(unknown, auth);
    QCOMPARE(r->status, 404);
    QCOMPARE(obj(r).value("code").toString(), QStringLiteral("nothing_found"));
    QCOMPARE(int(m_aiQuestions), 1); // „НЯМА“ е отговор, а не грешка
    QVERIFY(!savedSummary(unknown));
}

void TestApiServer::summaryForTwoAtOnce()
{
    const int book = addBook(QStringLiteral("Светослав Тертер"));
    const auto first = withAi(student(QStringLiteral("sum8@trakia-uni.bg")));
    const auto second = withAi(student(QStringLiteral("sum9@trakia-uni.bg")));
    int otherStatus = 0;
    const std::unique_ptr<QThread> other(QThread::create([&] { otherStatus = summary(book, second)->status; }));
    other->start();
    QCOMPARE(summary(book, first)->status, 200);
    other->wait();
    QCOMPARE(otherStatus, 200);
    QCOMPARE(int(m_aiQuestions), 1); // вторият е изчакал първия
}

void TestApiServer::readingSessionIdempotent()
{
    const auto auth = loginAsStudent(QStringLiteral("reader1@trakia-uni.bg"));
    completeProfile(auth);
    const QJsonObject session{{"clientId", "3f2b8c1e-0000-4000-8000-000000000001"},
                              {"editionId", m_pdfId},
                              {"startedAt", QDateTime::currentDateTime().addSecs(-3600).toString(Qt::ISODate)},
                              {"minutes", 25}};
    auto first = client().Post("/api/v1/reading-sessions", auth, json(session), "application/json");
    QVERIFY(first);
    QCOMPARE(first->status, 201);
    auto again = client().Post("/api/v1/reading-sessions", auth, json(session), "application/json");
    QCOMPARE(again->status, 200);
    QCOMPARE(obj(again).value("duplicate").toBool(), true);
    int count = 0;
    QStringList columns;
    m_server->runInWorker([&] {
        QSqlQuery q("SELECT * FROM reading_sessions WHERE client_id = '3f2b8c1e-0000-4000-8000-000000000001'");
        while (q.next())
            ++count;
        for (int i = 0; i < q.record().count(); ++i)
            columns << q.record().fieldName(i);
    });
    QCOMPARE(count, 1);
    // Нищо в сесията не казва кой е чел.
    QCOMPARE(columns, (QStringList{"id", "edition_id", "started_at", "minutes", "client_id"}));
}

void TestApiServer::readingSessionValidation()
{
    const auto auth = loginAsStudent();
    completeProfile(auth);
    const QString now = QDateTime::currentDateTime().toString(Qt::ISODate);
    auto tooLong = client().Post("/api/v1/reading-sessions", auth,
                                 json({{"editionId", m_pdfId}, {"startedAt", now}, {"minutes", 5000}}), "application/json");
    QCOMPARE(tooLong->status, 422);
    auto unknown = client().Post("/api/v1/reading-sessions", auth,
                                 json({{"editionId", 99999}, {"startedAt", now}, {"minutes", 5}}), "application/json");
    QCOMPARE(unknown->status, 422);
}

void TestApiServer::postWithoutJsonIsRejected()
{
    // Формуляр от чужд сайт (CSRF) - не е JSON.
    auto r = client().Post("/api/v1/auth/dev", "email=ivan@trakia-uni.bg", "application/x-www-form-urlencoded");
    QVERIFY(r);
    QCOMPARE(r->status, 415);
}

void TestApiServer::logoutEndsSession()
{
    const auto auth = loginAsStudent();
    QCOMPARE(client().Get("/api/v1/me", auth)->status, 200);
    QCOMPARE(client().Post("/api/v1/auth/logout", auth, "{}", "application/json")->status, 200);
    QCOMPARE(client().Get("/api/v1/me", auth)->status, 401);
}

void TestApiServer::deleteMeRemovesData()
{
    const auto auth = loginAsStudent(QStringLiteral("forget.me@trakia-uni.bg"));
    completeProfile(auth);
    const std::string edition = "/api/v1/editions/" + std::to_string(m_pdfId);
    QCOMPARE(client().Post(edition + "/notes", auth, json({{"body", "моя бележка"}}), "application/json")->status, 201);
    QCOMPARE(client().Delete("/api/v1/me", auth, "{}", "application/json")->status, 200);
    bool exists = true;
    int notes = -1;
    m_server->runInWorker([&] {
        exists = StudentRepository().student("forget.me@trakia-uni.bg").has_value();
        QSqlQuery q("SELECT COUNT(*) FROM notes WHERE student_email = 'forget.me@trakia-uni.bg'");
        notes = q.next() ? q.value(0).toInt() : -1;
    });
    QVERIFY(!exists);
    QCOMPARE(notes, 0);
    QCOMPARE(client().Get("/api/v1/me", auth)->status, 401);
}

void TestApiServer::googleLoginAccepted()
{
    const QByteArray token = fakeIdToken({{"iss", "https://accounts.google.com"},
                                          {"aud", "test-client"},
                                          {"exp", double(QDateTime::currentSecsSinceEpoch() + 600)},
                                          {"email", "Georgi@trakia-uni.bg"},
                                          {"email_verified", true},
                                          {"hd", "trakia-uni.bg"},
                                          {"name", "Георги"}});
    auto r = client().Post("/api/v1/auth/google", json({{"credential", QString::fromLatin1(token)}}), "application/json");
    QVERIFY(r);
    QCOMPARE(r->status, 200);
    QCOMPARE(obj(r).value("email").toString(), QStringLiteral("georgi@trakia-uni.bg"));
    QVERIFY(!r->get_header_value("Set-Cookie").empty());
}

void TestApiServer::googleLoginRejectedByGoogle()
{
    m_googleStatus = 400; // невалиден подпис / изтекъл
    const QByteArray token = fakeIdToken({{"iss", "https://accounts.google.com"}, {"aud", "test-client"},
                                          {"exp", double(QDateTime::currentSecsSinceEpoch() + 600)},
                                          {"email", "x@trakia-uni.bg"}, {"email_verified", true}, {"hd", "trakia-uni.bg"}});
    auto r = client().Post("/api/v1/auth/google", json({{"credential", QString::fromLatin1(token)}}), "application/json");
    QVERIFY(r);
    QCOMPARE(r->status, 401);
    QVERIFY(r->get_header_value("Set-Cookie").empty());
}

void TestApiServer::googleLoginWrongDomain()
{
    const QByteArray token = fakeIdToken({{"iss", "https://accounts.google.com"}, {"aud", "test-client"},
                                          {"exp", double(QDateTime::currentSecsSinceEpoch() + 600)},
                                          {"email", "someone@gmail.com"}, {"email_verified", true}});
    auto r = client().Post("/api/v1/auth/google", json({{"credential", QString::fromLatin1(token)}}), "application/json");
    QVERIFY(r);
    QCOMPARE(r->status, 401);
}

void TestApiServer::scholarSearchNormalizes()
{
    const auto auth = loginAsStudent();
    completeProfile(auth);
    auto r = client().Get("/api/v1/search/openalex?q=photosynthesis", auth);
    QVERIFY(r);
    QCOMPARE(r->status, 200);
    const QJsonObject o = obj(r);
    QCOMPARE(o.value("total").toDouble(), 790615.0);
    const QJsonArray results = o.value("results").toArray();
    QCOMPARE(results.size(), 2);
    const QJsonObject first = results.at(0).toObject();
    QCOMPARE(first.value("id").toString(), QStringLiteral("W1"));
    QCOMPARE(first.value("title").toString(), QStringLiteral("Light reactions in C4 plants")); // без HTML
    QCOMPARE(first.value("authors").toArray().size(), 5);
    QCOMPARE(first.value("moreAuthors").toBool(), true);
    QCOMPARE(first.value("venue").toString(), QStringLiteral("Plant Journal"));
    QCOMPARE(first.value("abstract").toString(), QStringLiteral("Plants convert light into light"));
    QCOMPARE(first.value("fullTextUrl").toString(), QStringLiteral("https://example.org/paper.pdf"));
    QCOMPARE(first.value("citedBy").toInt(), 42);
    const QJsonObject second = results.at(1).toObject();
    QCOMPARE(second.value("fullTextUrl").toString(), QString()); // "javascript:" не минава
    QCOMPARE(second.value("doi").toString(), QString());
    QVERIFY(!QString::fromStdString(r->body).contains("test-openalex-key")); // ключът не излиза навън
    // Броячи: служебните видове ("erratum") отпадат, областта е само число.
    const QJsonArray types = o.value("facets").toObject().value("type").toArray();
    QCOMPARE(types.size(), 2);
    QCOMPARE(types.at(0).toObject().value("key").toString(), QStringLiteral("article"));
    QCOMPARE(types.at(0).toObject().value("count").toInt(), 500);
    const QJsonArray fields = o.value("facets").toObject().value("field").toArray();
    QCOMPARE(fields.at(0).toObject().value("key").toString(), QStringLiteral("27"));
}

void TestApiServer::scholarSearchPassesFiltersAndKey()
{
    const auto auth = loginAsStudent();
    completeProfile(auth);
    QCOMPARE(client().Get("/api/v1/search/openalex?q=filters&oa=1&sort=cited&page=3", auth)->status, 200);
    std::string sent;
    {
        std::lock_guard<std::mutex> lock(m_openAlexMutex);
        sent = m_openAlexLastQuery;
    }
    const QUrlQuery q(QUrl(QString::fromStdString(sent)).query());
    QCOMPARE(q.queryItemValue("search"), QStringLiteral("filters"));
    QCOMPARE(q.queryItemValue("filter", QUrl::FullyDecoded), QStringLiteral("is_oa:true"));
    QCOMPARE(q.queryItemValue("sort", QUrl::FullyDecoded), QStringLiteral("cited_by_count:desc"));
    QCOMPARE(q.queryItemValue("page"), QStringLiteral("3"));
    QCOMPARE(q.queryItemValue("api_key"), QStringLiteral("test-openalex-key"));
}

void TestApiServer::scholarSearchIsCached()
{
    const auto auth = loginAsStudent();
    completeProfile(auth);
    QCOMPARE(client().Get("/api/v1/search/openalex?q=cache%20me", auth)->status, 200);
    const int hits = m_openAlexHits;
    QCOMPARE(client().Get("/api/v1/search/openalex?q=cache%20me", auth)->status, 200);
    QCOMPARE(int(m_openAlexHits), hits); // второто търсене е от паметта
    QCOMPARE(client().Get("/api/v1/search/openalex?q=cache%20me&sort=newest", auth)->status, 200);
    QCOMPARE(int(m_openAlexHits), hits + 1); // друга подредба - нова заявка, броячите са от паметта
    QCOMPARE(client().Get("/api/v1/search/openalex?q=cache%20me&page=2", auth)->status, 200);
    QCOMPARE(int(m_openAlexHits), hits + 2); // втора страница - без броячи
}

// Резултатите и двата брояча се искат едновременно: фалшивият OpenAlex не
// отговаря на никоя заявка, докато не получи и трите.
void TestApiServer::scholarRequestsGoTogether()
{
    const auto auth = loginAsStudent();
    completeProfile(auth);
    auto r = client().Get("/api/v1/search/openalex?q=together", auth);
    QVERIFY(r);
    QCOMPARE(r->status, 200);
    const QJsonObject facets = obj(r).value("facets").toObject();
    QCOMPARE(facets.value("type").toArray().size(), 2);
    QCOMPARE(facets.value("field").toArray().size(), 1);
}

void TestApiServer::scholarFiltersAreValidated()
{
    const auto auth = loginAsStudent();
    completeProfile(auth);
    {
        std::lock_guard<std::mutex> lock(m_openAlexMutex);
        m_openAlexFacetQueries.clear();
    }
    // "evil" и областта 99 са непознати, годините са разменени.
    QCOMPARE(client().Get("/api/v1/search/openalex?q=filters2&type=article,book,evil&lang=en,bg,xx1"
                          "&field=27,99&from=2024&to=2015&uni=1", auth)->status, 200);
    std::string sent;
    std::vector<std::string> facets;
    {
        std::lock_guard<std::mutex> lock(m_openAlexMutex);
        sent = m_openAlexLastQuery;
        facets = m_openAlexFacetQueries;
    }
    const QString all = QStringLiteral("type:article|book,publication_year:2015-2024,language:en|bg,"
                                       "primary_topic.field.id:27,authorships.institutions.lineage:I173112312");
    QCOMPARE(QUrlQuery(QUrl(QString::fromStdString(sent)).query()).queryItemValue("filter", QUrl::FullyDecoded), all);
    QCOMPARE(int(facets.size()), 2);
    for (const std::string &f : facets) {
        const QUrlQuery q(QUrl(QString::fromStdString(f)).query());
        const QString filter = q.queryItemValue("filter", QUrl::FullyDecoded);
        if (q.queryItemValue("group_by") == QLatin1String("type")) // броячът на вид - без филтъра по вид
            QVERIFY(!filter.contains("type:") && filter.contains("primary_topic.field.id:27"));
        else // броячът на област - без филтъра по област
            QVERIFY(filter.contains("type:article|book") && !filter.contains("primary_topic"));
    }
}

void TestApiServer::editionsYearFilter()
{
    const auto auth = loginAsStudent();
    completeProfile(auth);
    m_server->runInWorker([&] {
        QSqlQuery q;
        q.exec(QStringLiteral("UPDATE e_editions SET year = 2024 WHERE id = %1").arg(m_pdfId));
    });
    QCOMPARE(arr(client().Get("/api/v1/editions?from=2020", auth)).size(), 1); // изданието без година отпада
    QCOMPARE(arr(client().Get("/api/v1/editions?to=2000", auth)).size(), 0);
    QCOMPARE(arr(client().Get("/api/v1/editions", auth)).size(), 2);
}

void TestApiServer::scholarSearchErrors()
{
    QCOMPARE(client().Get("/api/v1/search/openalex?q=x")->status, 401);
    const auto auth = loginAsStudent();
    completeProfile(auth);
    QCOMPARE(client().Get("/api/v1/search/openalex?q=%20%20", auth)->status, 400);
    auto limited = client().Get("/api/v1/search/openalex?q=limit", auth);
    QVERIFY(limited);
    QCOMPARE(limited->status, 502);
    QVERIFY(obj(limited).value("error").toString().contains(QStringLiteral("лимит")));
    auto overload = client().Get("/api/v1/search/openalex?q=overload", auth);
    QCOMPARE(overload->status, 502);
    QCOMPARE(obj(overload).value("code").toString(), QStringLiteral("limit"));
}

// "+" в адрес значи интервал: преди "c++" стигаше до OpenAlex като "c" и
// излизаха статии за връзки C-C вместо за програмиране.
void TestApiServer::scholarSearchKeepsSymbols()
{
    const auto auth = loginAsStudent();
    completeProfile(auth);
    const auto sentFor = [&](const char *path, const char *param) {
        client().Get(path, auth);
        std::lock_guard<std::mutex> lock(m_openAlexMutex);
        httplib::Params params;
        httplib::detail::parse_query_text(m_openAlexLastQuery.substr(m_openAlexLastQuery.find('?') + 1), params);
        const auto it = params.find(param);
        return it == params.end() ? QString() : QString::fromStdString(it->second); // както го вижда сървърът отсреща
    };
    QCOMPARE(sentFor("/api/v1/search/openalex?q=c%2B%2B%20templates", "search"), QStringLiteral("\"c++\" templates"));
    QCOMPARE(sentFor("/api/v1/search/openalex?q=C%23", "search"), QStringLiteral("(Csharp OR \"C sharp\")"));
    QCOMPARE(sentFor("/api/v1/search/openalex?q=bruc*", "search.exact"), QStringLiteral("bruc*"));
    QCOMPARE(sentFor("/api/v1/search/openalex?q=10.1002/jbio.70317", "filter"), QStringLiteral("doi:10.1002/jbio.70317"));

    // OpenAlex брои "c++" като "c" - такъв брой не показваме.
    const auto page = obj(client().Get("/api/v1/search/openalex?q=c%2B%2B%20templates", auth));
    QCOMPARE(page.value("counted"), QJsonValue(false));
    QVERIFY(page.value("facets").toObject().isEmpty());
    QCOMPARE(obj(client().Get("/api/v1/search/openalex?q=C%23", auth)).value("counted"), QJsonValue(true));
}

void TestApiServer::searchSourcesAreListed()
{
    QCOMPARE(client().Get("/api/v1/search")->status, 401);
    const auto auth = loginAsStudent();
    completeProfile(auth);
    QHash<QString, bool> ready;
    for (const QJsonValue &v : arr(client().Get("/api/v1/search", auth)))
        ready.insert(v.toObject().value("key").toString(), v.toObject().value("ready").toBool());
    QCOMPARE(ready.size(), 5);
    QVERIFY(ready.value("openalex") && ready.value("pubmed"));
    QVERIFY(!ready.value("scopus") && !ready.value("wos")); // тук няма файл с ключове
}

// Самото търсене е в tst_databasesearch; тук - как стига до студента.
void TestApiServer::searchInOneDatabase()
{
    QCOMPARE(client().Get("/api/v1/search/pubmed?q=sheep")->status, 401); // само за влезли
    const auto auth = loginAsStudent();
    completeProfile(auth);
    auto r = client().Get("/api/v1/search/pubmed?q=sheep", auth);
    QCOMPARE(r->status, 200);
    QCOMPARE(obj(r).value("source").toString(), QStringLiteral("pubmed"));
    QCOMPARE(obj(r).value("total").toInt(), 0);
    r = client().Get("/api/v1/search/pubmed?q=sheep&field=27", auth);
    QCOMPARE(r->status, 422);
    QCOMPARE(obj(r).value("code").toString(), QStringLiteral("filters"));
    r = client().Get("/api/v1/search/scopus?q=sheep", auth);
    QCOMPARE(r->status, 502);
    QCOMPARE(obj(r).value("code").toString(), QStringLiteral("not_ready"));
    QCOMPARE(client().Get("/api/v1/search/nothing?q=sheep", auth)->status, 404);
    QCOMPARE(client().Get("/api/v1/search/pubmed?q=", auth)->status, 400);
}

void TestApiServer::resourcesHaveSearchTemplate()
{
    const auto auth = loginAsStudent();
    completeProfile(auth);
    m_server->runInWorker([] {
        QSqlQuery q;
        q.exec("INSERT INTO e_resources (name, url) VALUES ('ScienceDirect', 'https://www.sciencedirect.com/')");
    });
    QString scienceDirect, scopus = QStringLiteral("unset"), live;
    for (const QJsonValue &v : arr(client().Get("/api/v1/resources", auth))) {
        const QJsonObject r = v.toObject();
        if (r.value("name").toString() == QLatin1String("ScienceDirect"))
            scienceDirect = r.value("searchUrl").toString();
        if (r.value("name").toString() == QLatin1String("Scopus")) {
            scopus = r.value("searchUrl").toString();
            live = r.value("live").toString();
        }
    }
    QCOMPARE(scienceDirect, QStringLiteral("https://www.sciencedirect.com/search?qs={q}"));
    QCOMPARE(scopus, QString()); // няма публично описан адрес - копиране + отваряне
    QCOMPARE(live, QStringLiteral("scopus")); // но в нея се търси на живо
}

void TestApiServer::webAppFallbackToIndex()
{
    auto r = client().Get("/book/5");
    QVERIFY(r);
    QCOMPARE(r->status, 200);
    QVERIFY(QString::fromStdString(r->body).contains("<title>app</title>"));
    QVERIFY(!r->get_header_value("Content-Security-Policy").empty());
}

void TestApiServer::apiUnknownPathIs404Json()
{
    auto r = client().Get("/api/v1/nothing-here");
    QVERIFY(r);
    QCOMPARE(r->status, 404);
}

QTEST_GUILESS_MAIN(TestApiServer)
#include "tst_apiserver.moc"
