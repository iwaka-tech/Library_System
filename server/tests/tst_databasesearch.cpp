// Тестове на търсенето в Scopus, Web of Science, ProQuest и PubMed.
//
// Истинските бази искат ключ или мрежата на университета, затова тук ги
// замества един фалшив сървър. Той отговаря във формата от официалната им
// документация (папка data, данните са измислени) и помни какво сме го
// попитали.

#include "databasesearch.h"

#include "httplib.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

#include <mutex>
#include <thread>

namespace {

struct Sent // една заявка към фалшивия сървър
{
    std::string path;
    httplib::Params params; // от адреса и от тялото
    httplib::Headers headers;
    std::string target; // целият адрес
    std::chrono::steady_clock::time_point at;

    QString param(const char *name) const
    {
        const auto it = params.find(name);
        return it == params.end() ? QString() : QString::fromStdString(it->second);
    }
    QString header(const char *name) const
    {
        const auto it = headers.find(name);
        return it == headers.end() ? QString() : QString::fromStdString(it->second);
    }
};

// Готов отговор от папката data.
std::string answerFrom(const char *file)
{
    QFile f(QFINDTESTDATA(QStringLiteral("data/") + QLatin1String(file)));
    return f.open(QIODevice::ReadOnly) ? f.readAll().toStdString() : std::string();
}

} // namespace

class TestDatabaseSearch : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();
    void init();

    void sourcesTellWhatTheyCanDo();
    void databaseIsKnownByItsAddress();

    void scopusQuery();
    void scopusResults();
    void scopusWithoutResults();
    void scopusOutsideUniversity();

    void webOfScienceQuery();
    void webOfScienceResults();
    void proQuestQuery();
    void proQuestResults();
    void proQuestWithPassword();
    void proQuestOutsideUniversity();
    void pubMedQuery();
    void pubMedResults();
    void pubMedUnknownWord();

    void doiIsSearchedExactly();
    void symbolWords();
    void unsupportedFilterIsRefused();
    void missingKeyIsExplained();
    void resultsAreCached();
    void refusalPausesUntilKeysChange();
    void failureIsNotRemembered();
    void requestsAreSpacedOut();

private:
    std::optional<QJsonObject> search(const char *source, const QString &text,
                                      const std::function<void(SearchQuery &)> &filters = {});
    std::vector<Sent> sent();
    Sent last();
    void writeKeys(const QByteArray &text);

    QTemporaryDir m_dir;
    httplib::Server m_fake;
    std::thread m_thread;
    int m_port = 0;
    std::mutex m_mutex; // пази следващите три
    std::vector<Sent> m_sent;
    int m_status = 200;
    std::string m_body; // какво да отговори (празно = по подразбиране)
    int m_keysWritten = 0;

    HttpFetcher m_fetcher;
    std::unique_ptr<SearchKeysFile> m_keys;
    std::unique_ptr<DatabaseSearch> m_search;
    SourceError m_error;
};

void TestDatabaseSearch::initTestCase()
{
    const auto answer = [this](const std::string &body, const char *type) {
        return [this, body, type](const httplib::Request &req, httplib::Response &res) {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_sent.push_back({req.path, req.params, req.headers, req.target, std::chrono::steady_clock::now()});
            res.status = m_status;
            res.set_content(m_body.empty() ? body : m_body, type);
        };
    };
    m_fake.Get("/scopus/content/search/scopus", answer(answerFrom("scopus.json"), "application/json"));
    m_fake.Get("/wos/documents", answer(answerFrom("wos.json"), "application/json"));
    m_fake.Get("/proquest/search/sru/all_subscribed", answer(answerFrom("proquest.xml"), "text/xml"));
    m_fake.Post("/proquest/search/sru/all_subscribed", answer(answerFrom("proquest.xml"), "text/xml"));
    m_fake.Get("/pubmed/esearch.fcgi", answer(R"({"esearchresult":{"count":"30","idlist":["111","222"]}})", "application/json"));
    m_fake.Get("/pubmed/efetch.fcgi", answer(answerFrom("pubmed.xml"), "text/xml"));
    m_port = m_fake.bind_to_any_port("127.0.0.1");
    m_thread = std::thread([this] { m_fake.listen_after_bind(); });
    m_fake.wait_until_ready();
}

void TestDatabaseSearch::cleanupTestCase()
{
    m_fake.stop();
    m_thread.join();
}

void TestDatabaseSearch::init()
{
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_sent.clear();
        m_status = 200;
        m_body.clear();
    }
    writeKeys("[scopus]\napi_key=scopus-secret\n[wos]\napi_key=wos-secret\n");
    m_keys = std::make_unique<SearchKeysFile>(m_dir.filePath(QStringLiteral("server-keys.ini")));
    // Всеки тест започва с празна памет и без паузи.
    const auto url = [this](const char *path) { return QUrl(QStringLiteral("http://127.0.0.1:%1/%2").arg(m_port).arg(QLatin1String(path))); };
    const QString university = QStringLiteral("Trakia University");
    std::vector<std::unique_ptr<LiteratureSource>> sources;
    sources.push_back(makeScopusSource(url("scopus"), university));
    sources.push_back(makeWebOfScienceSource(url("wos"), university));
    sources.push_back(makeProQuestSource(url("proquest")));
    sources.push_back(makePubMedSource(url("pubmed"), university));
    m_search = std::make_unique<DatabaseSearch>(m_fetcher, *m_keys, std::move(sources));
    m_error = {};
}

void TestDatabaseSearch::writeKeys(const QByteArray &text)
{
    QFile file(m_dir.filePath(QStringLiteral("server-keys.ini")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    // Различен размер всеки път: файлът може да се смени в същата секунда.
    file.write(text + "; " + QByteArray(++m_keysWritten, 'x') + "\n");
}

std::optional<QJsonObject> TestDatabaseSearch::search(const char *source, const QString &text,
                                                      const std::function<void(SearchQuery &)> &filters)
{
    SearchQuery q;
    if (!q.setText(text))
        return std::nullopt;
    if (filters)
        filters(q);
    m_error = {};
    return m_search->search(QString::fromLatin1(source), q, &m_error);
}

std::vector<Sent> TestDatabaseSearch::sent()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_sent;
}

Sent TestDatabaseSearch::last()
{
    const auto all = sent();
    return all.empty() ? Sent{} : all.back();
}

void TestDatabaseSearch::sourcesTellWhatTheyCanDo()
{
    QHash<QString, QJsonObject> byKey;
    for (const QJsonValue &v : m_search->sources())
        byKey.insert(v.toObject().value("key").toString(), v.toObject());
    QCOMPARE(byKey.size(), 4);
    QCOMPARE(byKey.value("scopus").value("ready").toBool(), true);
    QCOMPARE(byKey.value("scopus").value("filters").toArray().size(), 7);
    QCOMPARE(byKey.value("wos").value("filters").toArray(), QJsonArray({"type", "year", "uni", "cited"}));
    QCOMPARE(byKey.value("proquest").value("types").toArray(), QJsonArray({"article"}));

    writeKeys("[proquest]\nenabled=false\n"); // без ключове
    for (const QJsonValue &v : m_search->sources())
        QCOMPARE(v.toObject().value("ready").toBool(), v.toObject().value("key").toString() == QLatin1String("pubmed"));
}

void TestDatabaseSearch::databaseIsKnownByItsAddress()
{
    QCOMPARE(m_search->keyForUrl("https://www.scopus.com/"), QStringLiteral("scopus"));
    QCOMPARE(m_search->keyForUrl("https://www.webofscience.com/wos"), QStringLiteral("wos"));
    QCOMPARE(m_search->keyForUrl("https://www.proquest.com"), QStringLiteral("proquest"));
    QCOMPARE(m_search->keyForUrl("https://notscopus.com/"), QString());
    QCOMPARE(m_search->keyForUrl("https://www.sciencedirect.com/"), QString());
}

void TestDatabaseSearch::scopusQuery()
{
    writeKeys("[scopus]\napi_key=scopus-secret\ninsttoken=token-secret\n");
    QVERIFY(search("scopus", "milk NOT (goat OR cow)", [](SearchQuery &q) {
        q.types = {"article", "dissertation"}; // дисертации в Scopus няма
        q.yearFrom = 2015;
        q.yearTo = 2020;
        q.languages = {"bg", "en"};
        q.fields = {11, 34};
        q.openAccessOnly = true;
        q.universityOnly = true;
        q.sort = "cited";
        q.page = 3;
    }));
    const Sent s = last();
    QCOMPARE(s.param("query"),
             QStringLiteral("TITLE-ABS-KEY-AUTH(milk AND NOT (goat OR cow)) AND DOCTYPE(ar) AND PUBYEAR > 2014 AND PUBYEAR < 2021"
                            " AND (LANGUAGE(bulgarian) OR LANGUAGE(english)) AND (SUBJAREA(AGRI) OR SUBJAREA(VETE))"
                            " AND OPENACCESS(1) AND AFFIL(\"Trakia University\")"));
    QCOMPARE(s.param("start"), QStringLiteral("40"));
    QCOMPARE(s.param("count"), QStringLiteral("20"));
    QCOMPARE(s.param("sort"), QStringLiteral("-citedby-count"));
    // Ключовете са в заглавия - не остават в адреса.
    QCOMPARE(s.header("X-ELS-APIKey"), QStringLiteral("scopus-secret"));
    QCOMPARE(s.header("X-ELS-Insttoken"), QStringLiteral("token-secret"));
    QVERIFY(!QString::fromStdString(s.target).contains("secret"));
}

void TestDatabaseSearch::scopusResults()
{
    const auto page = search("scopus", "milk");
    QVERIFY2(page, qPrintable(m_error.message));
    QCOMPARE(page->value("source").toString(), QStringLiteral("scopus"));
    QCOMPARE(page->value("total").toInt(), 137);
    QCOMPARE(page->value("results").toArray().size(), 2);
    const QJsonObject w = page->value("results").toArray().at(0).toObject();
    QCOMPARE(w.value("title").toString(), QStringLiteral("Milk yield of local sheep")); // без HTML
    QCOMPARE(w.value("authors").toArray(), QJsonArray({"Petrov I."}));
    QCOMPARE(w.value("firstAuthorOnly").toBool(), true);
    QCOMPARE(w.value("year").toInt(), 2021);
    QCOMPARE(w.value("type").toString(), QStringLiteral("article"));
    QCOMPARE(w.value("doi").toString(), QStringLiteral("https://doi.org/10.5555/scopus.1"));
    QCOMPARE(w.value("citedBy").toInt(), 12);
    QCOMPARE(w.value("openAccess").toBool(), true);
    QCOMPARE(w.value("abstract").toString(), QString()); // Elsevier не го разрешава
    QVERIFY(w.value("url").toString().startsWith("https://www.scopus.com/"));
    QCOMPARE(page->value("results").toArray().at(1).toObject().value("type").toString(), QString()); // "Erratum"
}

void TestDatabaseSearch::scopusWithoutResults()
{
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_body = R"({"search-results":{"opensearch:totalResults":"0","entry":[{"@_fa":"true","error":"Result set was empty"}]}})";
    }
    const auto page = search("scopus", "milk");
    QVERIFY(page);
    QCOMPARE(page->value("total").toInt(), 0);
    QCOMPARE(page->value("results").toArray().size(), 0);
}

void TestDatabaseSearch::scopusOutsideUniversity()
{
    std::unique_lock<std::mutex> lock(m_mutex);
    m_status = 401;
    m_body = R"({"service-error":{"status":{"statusCode":"AUTHORIZATION_ERROR","statusText":"..."}}})";
    lock.unlock();
    QVERIFY(!search("scopus", "milk"));
    QCOMPARE(m_error.code, QStringLiteral("network"));
    QVERIFY(m_error.message.contains("мрежата на университета"));
}

void TestDatabaseSearch::webOfScienceQuery()
{
    QVERIFY(search("wos", "petrov near \"sheep milk\" h5n1", [](SearchQuery &q) {
        q.types = {"article", "conference-paper"};
        q.yearTo = 2020;
        q.universityOnly = true;
        q.sort = "newest";
        q.page = 2;
    }));
    const Sent s = last();
    QCOMPARE(s.param("q"),
             QStringLiteral("((TS=(petrov) OR AU=(petrov)) AND (TS=(\"near\") OR AU=(\"near\"))"
                            " AND (TS=(\"sheep milk\") OR AU=(\"sheep milk\")) AND TS=(h5n1))"
                            " AND DT=(\"Article\" OR \"Proceedings Paper\") AND PY=(1900-2020) AND OG=(Trakia University*)"));
    QCOMPARE(s.param("db"), QStringLiteral("WOS"));
    QCOMPARE(s.param("page"), QStringLiteral("2"));
    QCOMPARE(s.param("sortField"), QStringLiteral("PY+D")); // "+" стига до базата
    QCOMPARE(s.header("X-ApiKey"), QStringLiteral("wos-secret"));
    QVERIFY(!QString::fromStdString(s.target).contains("secret"));
}

void TestDatabaseSearch::webOfScienceResults()
{
    const auto page = search("wos", "milk");
    QVERIFY2(page, qPrintable(m_error.message));
    QCOMPARE(page->value("total").toInt(), 58);
    const QJsonObject w = page->value("results").toArray().at(0).toObject();
    QCOMPARE(w.value("id").toString(), QStringLiteral("WOS:0001"));
    QCOMPARE(w.value("authors").toArray().size(), 2);
    QCOMPARE(w.value("year").toInt(), 2021);
    QCOMPARE(w.value("type").toString(), QStringLiteral("article"));
    QCOMPARE(w.value("citedBy").toInt(), 11); // от основната колекция
    QVERIFY(w.value("url").toString().startsWith("https://www.webofscience.com/"));
}

void TestDatabaseSearch::proQuestQuery()
{
    QVERIFY(search("proquest", "cheese \"sheep milk\"", [](SearchQuery &q) {
        q.types = {"article"};
        q.yearFrom = 2015;
        q.yearTo = 2020;
        q.sort = "newest";
        q.page = 2;
    }));
    const Sent s = last();
    QCOMPARE(s.param("query"),
             QStringLiteral("(cql.serverChoice = \"cheese\" and cql.serverChoice adj \"sheep milk\") and limitScholarlyJournals=1"
                            " and date >= 2015 and date <= 2020 sortBy date/descending"));
    QCOMPARE(s.param("startRecord"), QStringLiteral("21")); // тук броенето е от 1
    QCOMPARE(s.param("maximumRecords"), QStringLiteral("20"));
}

void TestDatabaseSearch::proQuestResults()
{
    const auto page = search("proquest", "cheese");
    QVERIFY2(page, qPrintable(m_error.message));
    QCOMPARE(page->value("total").toInt(), 4210);
    const QJsonObject w = page->value("results").toArray().at(0).toObject();
    QCOMPARE(w.value("id").toString(), QStringLiteral("900001"));
    QCOMPARE(w.value("title").toString(), QStringLiteral("Cheese & people"));
    QCOMPARE(w.value("authors").toArray(), QJsonArray({"Georgieva, Ana", "Dimov, Petar"}));
    QCOMPARE(w.value("year").toInt(), 2018);
    QCOMPARE(w.value("venue").toString(), QStringLiteral("Journal of Invented Dairy")); // списанието, не издателят
    QCOMPARE(w.value("type").toString(), QStringLiteral("article"));
    QCOMPARE(w.value("doi").toString(), QStringLiteral("https://doi.org/10.5555/pq.7"));
    QCOMPARE(w.value("abstract").toString(), QStringLiteral("About cheese."));
    QVERIFY(w.value("url").toString().contains("/abstract/"));
    QVERIFY(w.value("fullTextUrl").toString().contains("/fulltextPDF/"));
}

void TestDatabaseSearch::proQuestWithPassword()
{
    writeKeys("[proquest]\nusername=library\npassword=\"p;a,s&s\"\n");
    QVERIFY(search("proquest", "cheese"));
    const Sent s = last();
    QCOMPARE(s.param("x-username"), QStringLiteral("library"));
    QCOMPARE(s.param("x-password"), QStringLiteral("p;a,s&s"));
    QCOMPARE(QString::fromStdString(s.target), QStringLiteral("/proquest/search/sru/all_subscribed")); // паролата е в тялото
}

void TestDatabaseSearch::proQuestOutsideUniversity()
{
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_body = answerFrom("proquest-outside.xml"); // код 200, а грешката е вътре
    }
    QVERIFY(!search("proquest", "cheese"));
    QCOMPARE(m_error.code, QStringLiteral("network"));
}

void TestDatabaseSearch::pubMedQuery()
{
    QVERIFY(search("pubmed", "sheep brucellosis", [](SearchQuery &q) {
        q.types = {"article", "book"};
        q.yearFrom = 2015;
        q.languages = {"en"};
        q.openAccessOnly = true;
        q.universityOnly = true;
        q.sort = "newest";
        q.page = 2;
    }));
    const auto all = sent();
    QCOMPARE(int(all.size()), 2);
    QCOMPARE(all[0].param("term"),
             QStringLiteral("(sheep brucellosis) AND ((journal article[pt] NOT review[pt]) OR booksdocs[filter]) AND (english[la])"
                            " AND 2015:3000[dp] AND free full text[sb] AND \"Trakia University\"[ad]"));
    QCOMPARE(all[0].param("retstart"), QStringLiteral("20"));
    QCOMPARE(all[0].param("sort"), QStringLiteral("pub_date"));
    QCOMPARE(all[1].param("id"), QStringLiteral("111,222")); // една заявка за всички описания
}

void TestDatabaseSearch::pubMedResults()
{
    const auto page = search("pubmed", "sheep");
    QVERIFY2(page, qPrintable(m_error.message));
    QCOMPARE(page->value("total").toInt(), 30);
    const QJsonArray results = page->value("results").toArray();
    QCOMPARE(results.size(), 2);
    const QJsonObject w = results.at(0).toObject(); // редът е на търсенето, не на описанията
    QCOMPARE(w.value("id").toString(), QStringLiteral("111"));
    QCOMPARE(w.value("title").toString(), QStringLiteral("Role of Brucella in sheep."));
    QCOMPARE(w.value("authors").toArray(), QJsonArray({"Rada Ivanova", "Sheep Study Group"}));
    QCOMPARE(w.value("year").toInt(), 2018);
    QCOMPARE(w.value("type").toString(), QStringLiteral("review"));
    QCOMPARE(w.value("abstract").toString(), QStringLiteral("AIM: To see. RESULTS: p < 0.05 was seen."));
    QCOMPARE(w.value("doi").toString(), QStringLiteral("https://doi.org/10.5555/pm.1")); // а не от цитираната литература
    QCOMPARE(w.value("fullTextUrl").toString(), QStringLiteral("https://pmc.ncbi.nlm.nih.gov/articles/PMC77/"));
    QCOMPARE(w.value("url").toString(), QStringLiteral("https://pubmed.ncbi.nlm.nih.gov/111/"));
    const QJsonObject book = results.at(1).toObject();
    QCOMPARE(book.value("title").toString(), QStringLiteral("Sheep Handbook"));
    QCOMPARE(book.value("type").toString(), QStringLiteral("book"));
    QCOMPARE(book.value("year").toInt(), 2016);
}

void TestDatabaseSearch::pubMedUnknownWord()
{
    {
        std::lock_guard<std::mutex> lock(m_mutex); // PubMed би пропуснал думата и върнал всичко за овце
        m_body = R"({"esearchresult":{"count":"166892","idlist":["111"],"errorlist":{"phrasesnotfound":["овцр"]}}})";
    }
    const auto page = search("pubmed", "sheep овцр");
    QVERIFY(page);
    QCOMPARE(page->value("total").toInt(), 0);
    QCOMPARE(int(sent().size()), 1);
}

void TestDatabaseSearch::doiIsSearchedExactly()
{
    const QString doi = QStringLiteral("https://doi.org/10.5555/A(1)b");
    QVERIFY(search("scopus", doi));
    QCOMPARE(last().param("query"), QStringLiteral("DOI(\"10.5555/A(1)b\")"));
    QVERIFY(search("wos", doi));
    QCOMPARE(last().param("q"), QStringLiteral("DO=(\"10.5555/A(1)b\")"));
    QVERIFY(search("proquest", doi));
    QCOMPARE(last().param("query"), QStringLiteral("(cql.serverChoice adj \"10.5555/A(1)b\")"));
    QVERIFY(search("pubmed", doi));
    QCOMPARE(sent()[3].param("term"), QStringLiteral("\"10.5555/A(1)b\"[doi]"));
}

void TestDatabaseSearch::symbolWords()
{
    QVERIFY(search("scopus", "c++ \"C# language\""));
    QCOMPARE(last().param("query"), QStringLiteral("TITLE-ABS-KEY-AUTH({c++} {C# language})"));
    const size_t before = sent().size();
    // Тези бази биха търсили само "c" - по-добре обяснение, отколкото милиони случайни резултати.
    QVERIFY(!search("pubmed", "c++"));
    QCOMPARE(m_error.code, QStringLiteral("query"));
    QCOMPARE(m_error.message, QStringLiteral("PubMed не различава „c++“ от „c“."));
    QVERIFY(!search("proquest", "C++17"));
    QCOMPARE(sent().size(), before);
}

void TestDatabaseSearch::unsupportedFilterIsRefused()
{
    QVERIFY(!search("wos", "milk", [](SearchQuery &q) {
        q.languages = {"bg"};
        q.openAccessOnly = true;
    }));
    QCOMPARE(m_error.code, QStringLiteral("filters"));
    QCOMPARE(m_error.message, QStringLiteral("Web of Science няма филтър по език, филтър за свободен пълен текст."));
    QVERIFY(!search("proquest", "milk", [](SearchQuery &q) { q.types = {"dissertation"}; }));
    QCOMPARE(m_error.code, QStringLiteral("filters"));
    QVERIFY(!search("pubmed", "milk", [](SearchQuery &q) { q.sort = "cited"; }));
    QVERIFY(sent().empty());
}

void TestDatabaseSearch::missingKeyIsExplained()
{
    writeKeys("");
    QVERIFY(!search("scopus", "milk"));
    QCOMPARE(m_error.code, QStringLiteral("not_ready"));
    QVERIFY(!search("nothing", "milk"));
    QCOMPARE(m_error.code, QStringLiteral("unknown"));
    QVERIFY(sent().empty());
}

void TestDatabaseSearch::resultsAreCached()
{
    QVERIFY(search("scopus", "Milk"));
    QVERIFY(search("scopus", "milk"));
    QCOMPARE(int(sent().size()), 1);
    QVERIFY(search("scopus", "milk", [](SearchQuery &q) { q.page = 2; }));
    QCOMPARE(int(sent().size()), 2);
}

void TestDatabaseSearch::refusalPausesUntilKeysChange()
{
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_status = 401;
        m_body = R"({"message":"Unauthorized"})";
    }
    QVERIFY(!search("wos", "milk"));
    QCOMPARE(m_error.code, QStringLiteral("key"));
    QVERIFY(!m_error.message.contains("wos-secret"));
    QVERIFY(!search("wos", "cheese")); // не питаме пак веднага
    QCOMPARE(m_error.code, QStringLiteral("key"));
    QCOMPARE(int(sent().size()), 1);
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_status = 200;
        m_body.clear();
    }
    writeKeys("[wos]\napi_key=new-secret\n"); // новият ключ важи веднага, без рестарт
    QVERIFY2(search("wos", "cheese"), qPrintable(m_error.message));
    QCOMPARE(last().header("X-ApiKey"), QStringLiteral("new-secret"));
}

void TestDatabaseSearch::failureIsNotRemembered()
{
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_status = 500;
    }
    QVERIFY(!search("scopus", "milk"));
    QCOMPARE(m_error.code, QStringLiteral("down"));
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_status = 200;
    }
    QVERIFY(search("scopus", "milk")); // "Опитай пак" наистина опитва пак
}

void TestDatabaseSearch::requestsAreSpacedOut()
{
    // PubMed: до 3 заявки в секунда, а едно търсене е две заявки.
    std::thread other([this] {
        SearchQuery q;
        q.setText(QStringLiteral("goat"));
        m_search->search(QStringLiteral("pubmed"), q, nullptr);
    });
    search("pubmed", "sheep");
    other.join();
    const auto all = sent();
    QCOMPARE(int(all.size()), 4);
    for (size_t i = 1; i < all.size(); ++i) {
        const auto gap = std::chrono::duration_cast<std::chrono::milliseconds>(all[i].at - all[i - 1].at).count();
        QVERIFY2(gap >= 300, qPrintable(QString::number(gap)));
    }
}

QTEST_GUILESS_MAIN(TestDatabaseSearch)
#include "tst_databasesearch.moc"
