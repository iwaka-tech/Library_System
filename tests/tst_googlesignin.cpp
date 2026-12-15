// Тестове за входа с Google.
//
// Истинският Google не се вика: пускаме "фалшив Google" (малък HTTP сървър
// на 127.0.0.1, който отговаря като token endpoint-а) и "фалшив браузър"
// (вместо да отваря страница, сам праща пренасочването към програмата).
// Така се проверява целият процес - локален сървър, state, PKCE, размяна
// на кода, проверка на id_token - без мрежа и без истински акаунт.

#include "googlesignin.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QUrlQuery>
#include <QtTest>

namespace {

const QString kClientId = QStringLiteral("test-client.apps.googleusercontent.com");
const qint64 kNow = 1'800'000'000;

// Сглобява id_token (JWT) с дадените данни. Подписът е фалшив - програмата
// не го проверява, защото получава токена директно от Google по HTTPS.
QByteArray makeIdToken(const QJsonObject &overrides = {}, const QStringList &remove = {})
{
    QJsonObject claims{{"iss", "https://accounts.google.com"},
                       {"aud", kClientId},
                       {"exp", double(kNow + 3600)},
                       {"email", "Maria.Petrova@trakia-uni.bg"},
                       {"email_verified", true},
                       {"hd", "trakia-uni.bg"},
                       {"name", "Мария Петрова"}};
    for (auto it = overrides.begin(); it != overrides.end(); ++it)
        claims.insert(it.key(), it.value());
    for (const QString &key : remove)
        claims.remove(key);
    const auto b64 = QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals;
    return QByteArray(R"({"alg":"RS256"})").toBase64(b64) + '.'
           + QJsonDocument(claims).toJson(QJsonDocument::Compact).toBase64(b64) + ".c2lnbmF0dXJl";
}

// Фалшив token endpoint: приема една POST заявка, пази я и връща JSON.
class FakeTokenServer : public QTcpServer
{
public:
    QByteArray response;
    int status = 200;
    QUrlQuery receivedForm;

    FakeTokenServer()
    {
        listen(QHostAddress::LocalHost, 0);
        connect(this, &QTcpServer::newConnection, this, [this] {
            QTcpSocket *s = nextPendingConnection();
            connect(s, &QTcpSocket::readyRead, s, [this, s] {
                QByteArray data = s->property("d").toByteArray() + s->readAll();
                s->setProperty("d", data);
                const int end = data.indexOf("\r\n\r\n");
                if (end < 0)
                    return;
                const QByteArray head = data.left(end).toLower();
                const int pos = head.indexOf("content-length:");
                const int length = head.mid(pos + 15, head.indexOf("\r\n", pos) - pos - 15).trimmed().toInt();
                if (data.size() < end + 4 + length)
                    return;
                receivedForm = QUrlQuery(QString::fromUtf8(data.mid(end + 4, length)));
                s->write("HTTP/1.1 " + QByteArray::number(status) + " X\r\nContent-Type: application/json\r\n"
                         "Content-Length: " + QByteArray::number(response.size()) + "\r\nConnection: close\r\n\r\n"
                         + response);
                s->disconnectFromHost();
            });
        });
    }
    QUrl url() const { return QUrl(QStringLiteral("http://127.0.0.1:%1/token").arg(serverPort())); }
};

} // namespace

class TestGoogleSignIn : public QObject
{
    Q_OBJECT

private slots:
    // --- чисти функции ---
    void pkceMatchesRfc7636Example();
    void randomTokenIsUrlSafeAndUnique();
    void authorizationUrlHasAllParameters();
    void idToken_valid();
    void idToken_rejected_data();
    void idToken_rejected();
    void idToken_verifiedAsText();

    // --- файл с настройки ---
    void config_googleFormat();
    void config_flatWithDomain();
    void config_errors_data();
    void config_errors();

    // --- целият процес с фалшив Google ---
    void flow_success();
    void flow_ignoresForeignState();
    void flow_userCancelsInBrowser();
    void flow_tokenEndpointError();
    void flow_personalAccountIsRejected();
    void flow_timeout();

private:
    GoogleOAuthConfig testConfig(const FakeTokenServer &server) const;
    // Пуска входа; браузърът "връща" code и state (или промени в тях).
    void runFlow(GoogleSignIn &signIn, const std::function<QUrlQuery(const QUrlQuery &)> &browserReply,
                 QUrl *authUrl = nullptr);
    QNetworkAccessManager m_browser;
};

// ---------------------------------------------------------------------

void TestGoogleSignIn::pkceMatchesRfc7636Example()
{
    // Пример от RFC 7636, приложение B.
    QCOMPARE(GoogleAuth::codeChallenge(QStringLiteral("dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk")),
             QStringLiteral("E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM"));
}

void TestGoogleSignIn::randomTokenIsUrlSafeAndUnique()
{
    const QRegularExpression urlSafe(QStringLiteral("^[A-Za-z0-9_-]{43}$"));
    QSet<QString> seen;
    for (int i = 0; i < 100; ++i) {
        const QString token = GoogleAuth::randomToken();
        QVERIFY2(urlSafe.match(token).hasMatch(), qPrintable(token));
        seen.insert(token);
    }
    QCOMPARE(seen.size(), 100);
}

void TestGoogleSignIn::authorizationUrlHasAllParameters()
{
    GoogleOAuthConfig config;
    config.clientId = kClientId;
    const QUrl url = GoogleAuth::authorizationUrl(config, QStringLiteral("http://127.0.0.1:5000/"),
                                                  QStringLiteral("st"), QStringLiteral("ch"));
    QCOMPARE(url.host(), QStringLiteral("accounts.google.com"));
    QCOMPARE(url.scheme(), QStringLiteral("https"));
    const QUrlQuery q(url);
    QCOMPARE(q.queryItemValue("client_id"), kClientId);
    QCOMPARE(q.queryItemValue("redirect_uri", QUrl::FullyDecoded), QStringLiteral("http://127.0.0.1:5000/"));
    QCOMPARE(q.queryItemValue("response_type"), QStringLiteral("code"));
    QCOMPARE(q.queryItemValue("scope", QUrl::FullyDecoded), QStringLiteral("openid email profile"));
    QCOMPARE(q.queryItemValue("state"), QStringLiteral("st"));
    QCOMPARE(q.queryItemValue("code_challenge"), QStringLiteral("ch"));
    QCOMPARE(q.queryItemValue("code_challenge_method"), QStringLiteral("S256"));
    QCOMPARE(q.queryItemValue("hd"), QStringLiteral("trakia-uni.bg"));
}

void TestGoogleSignIn::idToken_valid()
{
    GoogleOAuthConfig config;
    config.clientId = kClientId;
    QString error;
    const auto user = GoogleAuth::userFromIdToken(makeIdToken(), config, kNow, &error);
    QVERIFY2(user, qPrintable(error));
    QCOMPARE(user->email, QStringLiteral("maria.petrova@trakia-uni.bg"));
    QCOMPARE(user->name, QStringLiteral("Мария Петрова"));
}

void TestGoogleSignIn::idToken_rejected_data()
{
    QTest::addColumn<QByteArray>("token");
    QTest::newRow("личен gmail") << makeIdToken({{"email", "maria@gmail.com"}}, {"hd"});
    QTest::newRow("друг домейн в hd") << makeIdToken({{"hd", "uni-sofia.bg"}});
    QTest::newRow("правилен имейл, без hd") << makeIdToken({}, {"hd"});
    QTest::newRow("поддомейн") << makeIdToken({{"email", "x@evil.trakia-uni.bg"}});
    QTest::newRow("непотвърден имейл") << makeIdToken({{"email_verified", false}});
    QTest::newRow("за друго приложение") << makeIdToken({{"aud", "other.apps.googleusercontent.com"}});
    QTest::newRow("не е от Google") << makeIdToken({{"iss", "https://evil.example"}});
    QTest::newRow("изтекъл") << makeIdToken({{"exp", double(kNow - 3600)}});
    QTest::newRow("без имейл") << makeIdToken({}, {"email"});
    QTest::newRow("не е JWT") << QByteArray("abc");
    QTest::newRow("празен") << QByteArray();
}

void TestGoogleSignIn::idToken_rejected()
{
    QFETCH(QByteArray, token);
    GoogleOAuthConfig config;
    config.clientId = kClientId;
    QString error;
    QVERIFY(!GoogleAuth::userFromIdToken(token, config, kNow, &error));
    QVERIFY(!error.isEmpty());
}

void TestGoogleSignIn::idToken_verifiedAsText()
{
    GoogleOAuthConfig config;
    config.clientId = kClientId;
    QVERIFY(GoogleAuth::userFromIdToken(makeIdToken({{"email_verified", "true"}}), config, kNow, nullptr));
    // Малко закъснение на часовника (до 5 мин.) се търпи.
    QVERIFY(GoogleAuth::userFromIdToken(makeIdToken({{"exp", double(kNow - 60)}}), config, kNow, nullptr));
}

// ---------------------------------------------------------------------

void TestGoogleSignIn::config_googleFormat()
{
    QTemporaryDir dir;
    const QString path = dir.filePath("google_oauth.json");
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(R"({"installed":{"client_id":"abc.apps.googleusercontent.com","client_secret":"s3","auth_uri":"https://evil"}})");
    f.close();
    QString error;
    const auto config = GoogleOAuthConfig::load(path, &error);
    QVERIFY2(config, qPrintable(error));
    QCOMPARE(config->clientId, QStringLiteral("abc.apps.googleusercontent.com"));
    QCOMPARE(config->clientSecret, QStringLiteral("s3"));
    QCOMPARE(config->allowedDomain, QStringLiteral("trakia-uni.bg"));
    // Адресите на Google не се вземат от файла.
    QCOMPARE(config->authUri.host(), QStringLiteral("accounts.google.com"));
}

void TestGoogleSignIn::config_flatWithDomain()
{
    QTemporaryDir dir;
    const QString path = dir.filePath("google_oauth.json");
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(R"({"client_id":"abc","allowed_domain":"Example.EDU"})");
    f.close();
    const auto config = GoogleOAuthConfig::load(path, nullptr);
    QVERIFY(config);
    QCOMPARE(config->allowedDomain, QStringLiteral("example.edu"));
}

void TestGoogleSignIn::config_errors_data()
{
    QTest::addColumn<QByteArray>("content");
    QTest::addColumn<QString>("expected");
    QTest::newRow("липсва файл") << QByteArray() << "Липсва";
    QTest::newRow("не е JSON") << QByteArray("{oops") << "JSON";
    QTest::newRow("без client_id") << QByteArray(R"({"installed":{}})") << "client_id";
}

void TestGoogleSignIn::config_errors()
{
    QFETCH(QByteArray, content);
    QFETCH(QString, expected);
    QTemporaryDir dir;
    const QString path = dir.filePath("google_oauth.json");
    if (!content.isEmpty()) {
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(content);
    }
    QString error;
    QVERIFY(!GoogleOAuthConfig::load(path, &error));
    QVERIFY2(error.contains(expected), qPrintable(error));
}

// ---------------------------------------------------------------------

GoogleOAuthConfig TestGoogleSignIn::testConfig(const FakeTokenServer &server) const
{
    GoogleOAuthConfig config;
    config.clientId = kClientId;
    config.clientSecret = QStringLiteral("secret+/=");
    config.tokenUri = server.url();
    return config;
}

void TestGoogleSignIn::runFlow(GoogleSignIn &signIn,
                               const std::function<QUrlQuery(const QUrlQuery &)> &browserReply, QUrl *authUrl)
{
    signIn.setBrowserOpener([this, browserReply, authUrl](const QUrl &url) {
        if (authUrl)
            *authUrl = url;
        const QUrlQuery q(url);
        QUrl redirect(q.queryItemValue("redirect_uri", QUrl::FullyDecoded));
        // Браузърите питат и за иконка - програмата трябва да я пренебрегне.
        QUrl favicon = redirect;
        favicon.setPath(QStringLiteral("/favicon.ico"));
        m_browser.get(QNetworkRequest(favicon));
        QUrlQuery back;
        back.addQueryItem("state", q.queryItemValue("state"));
        back.addQueryItem("code", "4/0Ab_code+with/special=chars");
        redirect.setQuery(browserReply(back));
        m_browser.get(QNetworkRequest(redirect));
        return true;
    });
    signIn.start();
}

void TestGoogleSignIn::flow_success()
{
    FakeTokenServer google;
    google.response = QJsonDocument(QJsonObject{{"id_token", QString::fromLatin1(makeIdToken({{"exp", 4e9}}))}}).toJson();
    GoogleSignIn signIn(testConfig(google));
    QSignalSpy ok(&signIn, &GoogleSignIn::succeeded);
    QSignalSpy failed(&signIn, &GoogleSignIn::failed);
    QUrl authUrl;
    runFlow(signIn, [](const QUrlQuery &q) { return q; }, &authUrl);

    QTRY_COMPARE(ok.size() + failed.size(), 1);
    QVERIFY2(failed.isEmpty(), failed.isEmpty() ? "" : qPrintable(failed.first().first().toString()));
    QCOMPARE(ok.first().first().value<GoogleUser>().email, QStringLiteral("maria.petrova@trakia-uni.bg"));

    // Какво е изпратила програмата към "Google".
    const QUrlQuery &form = google.receivedForm;
    QCOMPARE(form.queryItemValue("grant_type"), QStringLiteral("authorization_code"));
    QCOMPARE(form.queryItemValue("code", QUrl::FullyDecoded), QStringLiteral("4/0Ab_code+with/special=chars"));
    QCOMPARE(form.queryItemValue("client_secret", QUrl::FullyDecoded), QStringLiteral("secret+/="));
    QCOMPARE(form.queryItemValue("redirect_uri", QUrl::FullyDecoded),
             QUrlQuery(authUrl).queryItemValue("redirect_uri", QUrl::FullyDecoded));
    // PKCE: изпратеният verifier отговаря на challenge-а от адреса за вход.
    QCOMPARE(GoogleAuth::codeChallenge(form.queryItemValue("code_verifier")),
             QUrlQuery(authUrl).queryItemValue("code_challenge"));
}

void TestGoogleSignIn::flow_ignoresForeignState()
{
    // Заявка с чужд state не трябва да стигне до Google.
    FakeTokenServer google;
    GoogleSignIn signIn(testConfig(google));
    signIn.setTimeoutMs(1500);
    QSignalSpy ok(&signIn, &GoogleSignIn::succeeded);
    QSignalSpy failed(&signIn, &GoogleSignIn::failed);
    runFlow(signIn, [](QUrlQuery q) {
        q.removeQueryItem("state");
        q.addQueryItem("state", "attacker");
        return q;
    });
    QTRY_COMPARE_WITH_TIMEOUT(failed.size(), 1, 5000); // само изтичането на времето
    QVERIFY(ok.isEmpty());
    QVERIFY(google.receivedForm.isEmpty());
}

void TestGoogleSignIn::flow_userCancelsInBrowser()
{
    FakeTokenServer google;
    GoogleSignIn signIn(testConfig(google));
    QSignalSpy failed(&signIn, &GoogleSignIn::failed);
    runFlow(signIn, [](QUrlQuery q) {
        q.removeQueryItem("code");
        q.addQueryItem("error", "access_denied");
        return q;
    });
    QTRY_COMPARE(failed.size(), 1);
    QVERIFY(failed.first().first().toString().contains(QStringLiteral("отказан")));
    QVERIFY(google.receivedForm.isEmpty());
}

void TestGoogleSignIn::flow_tokenEndpointError()
{
    FakeTokenServer google;
    google.status = 400;
    google.response = R"({"error":"invalid_grant","error_description":"Bad Request"})";
    GoogleSignIn signIn(testConfig(google));
    QSignalSpy failed(&signIn, &GoogleSignIn::failed);
    runFlow(signIn, [](const QUrlQuery &q) { return q; });
    QTRY_COMPARE(failed.size(), 1);
    QVERIFY2(failed.first().first().toString().contains("Bad Request"), qPrintable(failed.first().first().toString()));
}

void TestGoogleSignIn::flow_personalAccountIsRejected()
{
    FakeTokenServer google;
    google.response = QJsonDocument(QJsonObject{
        {"id_token", QString::fromLatin1(makeIdToken({{"email", "maria@gmail.com"}, {"exp", 4e9}}, {"hd"}))}}).toJson();
    GoogleSignIn signIn(testConfig(google));
    QSignalSpy ok(&signIn, &GoogleSignIn::succeeded);
    QSignalSpy failed(&signIn, &GoogleSignIn::failed);
    runFlow(signIn, [](const QUrlQuery &q) { return q; });
    QTRY_COMPARE(failed.size(), 1);
    QVERIFY(ok.isEmpty());
    QVERIFY(failed.first().first().toString().contains("maria@gmail.com"));
}

void TestGoogleSignIn::flow_timeout()
{
    FakeTokenServer google;
    GoogleSignIn signIn(testConfig(google));
    signIn.setTimeoutMs(200);
    signIn.setBrowserOpener([](const QUrl &) { return true; }); // потребителят не прави нищо
    QSignalSpy failed(&signIn, &GoogleSignIn::failed);
    signIn.start();
    QTRY_COMPARE(failed.size(), 1);
    QVERIFY(failed.first().first().toString().contains(QStringLiteral("изтече")));
}

QTEST_GUILESS_MAIN(TestGoogleSignIn)
#include "tst_googlesignin.moc"
