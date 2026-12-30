// Тестове за студентското приложение на един компютър (програмата „Студенти“
// от готовата папка): порт, пробен вход, второ пускане върху същите данни.

#include "httpserver.h"
#include "localserver.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

class TestLocalServer : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup() { m_dir.reset(); }

    void servesAppAndTrialLogin();
    void keepsThePort();
    void takesNextPortWhenBusy();
    void secondStartFindsTheFirst();
    void googleReplacesTrialLogin();
    void explainsMissingApp();
    void explainsBrokenDatabase();

private:
    QString data() const { return m_dir->filePath(QStringLiteral("моята библиотека/данни")); }
    QString web() const { return m_dir->filePath(QStringLiteral("моята библиотека/програма/web")); }
    QSettings settings() const { return QSettings(data() + QStringLiteral("/settings.ini"), QSettings::IniFormat); }

    static int freePort()
    {
        QTcpServer probe;
        return probe.listen(QHostAddress::LocalHost) ? probe.serverPort() : 0;
    }
    static QJsonObject loginOptions(const LocalServer &server)
    {
        const auto r = httplib::Client("127.0.0.1", server.address().port()).Get("/api/v1/auth/config");
        return r ? QJsonDocument::fromJson(QByteArray::fromStdString(r->body)).object() : QJsonObject();
    }
    static void write(const QString &path, const QByteArray &data)
    {
        QVERIFY(QDir().mkpath(QFileInfo(path).path()));
        QFile f(path);
        QVERIFY2(f.open(QIODevice::WriteOnly), qPrintable(path));
        f.write(data);
    }

    std::unique_ptr<QTemporaryDir> m_dir;
};

// Папката нарочно е с кирилица и интервал - така може да се казва и истинската.
void TestLocalServer::init()
{
    m_dir = std::make_unique<QTemporaryDir>();
    write(web() + QStringLiteral("/index.html"), "<!doctype html><title>app</title>");
    write(web() + QStringLiteral("/assets/app.js"), "let a = 1");
    write(data() + QStringLiteral("/settings.ini"), "[students]\nport=" + QByteArray::number(freePort()));
}

void TestLocalServer::servesAppAndTrialLogin()
{
    LocalServer server(data(), web());
    QString error;
    QVERIFY2(server.start(&error) == LocalServer::State::Running, qPrintable(error));
    QCOMPARE(server.address().host(), QStringLiteral("localhost"));
    QVERIFY(QFile::exists(data() + QStringLiteral("/library.db"))); // базата се създава сама

    httplib::Client browser("127.0.0.1", server.address().port());
    const auto page = browser.Get("/"), script = browser.Get("/assets/app.js");
    QVERIFY(page && script);
    QVERIFY(page->body.find("<title>app</title>") != std::string::npos);
    QCOMPARE(script->body, std::string("let a = 1"));

    QVERIFY(server.isTrialLogin());
    QVERIFY(loginOptions(server).value("devLogin").toBool());
    const auto login = browser.Post("/api/v1/auth/dev", R"({"email":"primer01@trakia-uni.bg"})", "application/json");
    QVERIFY(login);
    QCOMPARE(login->status, 200);
    QVERIFY(login->get_header_value("Set-Cookie").find("Secure") == std::string::npos); // иначе браузърът не я пази по http
}

void TestLocalServer::keepsThePort()
{
    const int port = settings().value("students/port").toInt();
    for (int time = 0; time < 2; ++time) {
        LocalServer server(data(), web());
        QVERIFY(server.start(nullptr) == LocalServer::State::Running);
        QCOMPARE(server.address().port(), port);
    }
}

void TestLocalServer::takesNextPortWhenBusy()
{
    const int port = settings().value("students/port").toInt();
    QTcpServer other;
    QVERIFY(other.listen(QHostAddress::LocalHost, quint16(port)));
    {
        LocalServer server(data(), web());
        QVERIFY(server.start(nullptr) == LocalServer::State::Running);
        QVERIFY(server.address().port() > port);
        QCOMPARE(settings().value("students/port").toInt(), server.address().port()); // и следващия път ще е този
    }
}

void TestLocalServer::secondStartFindsTheFirst()
{
    LocalServer first(data(), web());
    QVERIFY(first.start(nullptr) == LocalServer::State::Running);
    LocalServer second(data(), web());
    QVERIFY(second.start(nullptr) == LocalServer::State::AlreadyRunning);
    QCOMPARE(second.address(), first.address()); // отваря се същият адрес
}

void TestLocalServer::googleReplacesTrialLogin()
{
    settings().setValue("students/google_client_id", "test-client");
    LocalServer server(data(), web());
    QVERIFY(server.start(nullptr) == LocalServer::State::Running);
    QVERIFY(!server.isTrialLogin());
    QCOMPARE(loginOptions(server).value("googleClientId").toString(), QStringLiteral("test-client"));
    const auto login = httplib::Client("127.0.0.1", server.address().port())
                           .Post("/api/v1/auth/dev", R"({"email":"primer01@trakia-uni.bg"})", "application/json");
    QVERIFY(login);
    QCOMPARE(login->status, 404); // без парола вече не се влиза
}

void TestLocalServer::explainsMissingApp()
{
    LocalServer server(data(), m_dir->filePath(QStringLiteral("няма")));
    QString error;
    QVERIFY(server.start(&error) == LocalServer::State::Failed);
    QVERIFY2(error.contains(QStringLiteral("Липсва уеб приложението")), qPrintable(error));
}

void TestLocalServer::explainsBrokenDatabase()
{
    write(data() + QStringLiteral("/library.db"), QByteArray(5000, 'x'));
    LocalServer server(data(), web());
    QString error;
    QVERIFY(server.start(&error) == LocalServer::State::Failed);
    QVERIFY(!error.isEmpty());
}

QTEST_GUILESS_MAIN(TestLocalServer)
#include "tst_localserver.moc"
