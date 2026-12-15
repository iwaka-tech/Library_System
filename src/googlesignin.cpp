#include "googlesignin.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUrlQuery>

namespace {

const auto kBase64Url = QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals;

void setError(QString *errorMessage, const QString &text)
{
    if (errorMessage)
        *errorMessage = text;
}

} // namespace

// --- настройки ---------------------------------------------------------------

QString GoogleOAuthConfig::defaultFilePath()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
        .filePath(QStringLiteral("google_oauth.json"));
}

std::optional<GoogleOAuthConfig> GoogleOAuthConfig::load(const QString &path, QString *errorMessage)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        setError(errorMessage, QStringLiteral("Липсва файлът с настройки за вход с Google:\n%1")
                                   .arg(QDir::toNativeSeparators(path)));
        return std::nullopt;
    }
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (!doc.isObject()) {
        setError(errorMessage, QStringLiteral("Файлът %1 не е валиден JSON: %2")
                                   .arg(QDir::toNativeSeparators(path), parseError.errorString()));
        return std::nullopt;
    }
    // Файлът, който Google Cloud Console дава за "Desktop app", е във вида
    // {"installed": {"client_id": ..., "client_secret": ...}} - приемаме
    // го директно, както и плосък обект със същите полета.
    QJsonObject json = doc.object();
    if (json.contains(QStringLiteral("installed")))
        json = json.value(QStringLiteral("installed")).toObject();

    GoogleOAuthConfig config;
    config.clientId = json.value(QStringLiteral("client_id")).toString().trimmed();
    config.clientSecret = json.value(QStringLiteral("client_secret")).toString().trimmed();
    // allowed_domain нарочно НЕ се чете от файла на Google - домейнът е
    // правило на системата, затова се задава само ръчно.
    const QString domain = doc.object().value(QStringLiteral("allowed_domain")).toString().trimmed();
    if (!domain.isEmpty())
        config.allowedDomain = domain.toLower();
    if (config.clientId.isEmpty()) {
        setError(errorMessage, QStringLiteral("Във файла %1 липсва client_id.")
                                   .arg(QDir::toNativeSeparators(path)));
        return std::nullopt;
    }
    return config;
}

// --- чисти функции -----------------------------------------------------------

QString GoogleAuth::randomToken()
{
    // 32 случайни байта от криптографски сигурен генератор -> 43 знака.
    QByteArray bytes(32, Qt::Uninitialized);
    QRandomGenerator::system()->generate(bytes.begin(), bytes.end());
    return QString::fromLatin1(bytes.toBase64(kBase64Url));
}

QString GoogleAuth::codeChallenge(const QString &verifier)
{
    const QByteArray hash = QCryptographicHash::hash(verifier.toLatin1(), QCryptographicHash::Sha256);
    return QString::fromLatin1(hash.toBase64(kBase64Url));
}

QUrl GoogleAuth::authorizationUrl(const GoogleOAuthConfig &config, const QString &redirectUri,
                                  const QString &state, const QString &challenge)
{
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("client_id"), config.clientId);
    query.addQueryItem(QStringLiteral("redirect_uri"), redirectUri);
    query.addQueryItem(QStringLiteral("response_type"), QStringLiteral("code"));
    query.addQueryItem(QStringLiteral("scope"), QStringLiteral("openid email profile"));
    query.addQueryItem(QStringLiteral("state"), state);
    query.addQueryItem(QStringLiteral("code_challenge"), challenge);
    query.addQueryItem(QStringLiteral("code_challenge_method"), QStringLiteral("S256"));
    // hd = подсказка към Google да предложи акаунтите от този домейн.
    // Това НЕ е защита (адресът може да се промени в браузъра) -
    // истинската проверка е в userFromIdToken().
    query.addQueryItem(QStringLiteral("hd"), config.allowedDomain);
    query.addQueryItem(QStringLiteral("prompt"), QStringLiteral("select_account"));

    QUrl url = config.authUri;
    url.setQuery(query);
    return url;
}

std::optional<GoogleUser> GoogleAuth::userFromIdToken(const QByteArray &idToken, const GoogleOAuthConfig &config,
                                                      qint64 nowSecs, QString *errorMessage)
{
    // id_token е JWT: три части, разделени с точка - заглавие, данни, подпис.
    // Подписът не се проверява: получаваме токена директно от Google по
    // HTTPS (а не от браузъра), а Google изрично позволява това.
    const QList<QByteArray> parts = idToken.split('.');
    if (parts.size() != 3) {
        setError(errorMessage, QStringLiteral("Google върна невалиден отговор (id_token)."));
        return std::nullopt;
    }
    const QJsonObject claims = QJsonDocument::fromJson(QByteArray::fromBase64(parts.at(1), kBase64Url)).object();

    const QString issuer = claims.value(QStringLiteral("iss")).toString();
    if (issuer != QStringLiteral("https://accounts.google.com") && issuer != QStringLiteral("accounts.google.com")) {
        setError(errorMessage, QStringLiteral("Отговорът не е издаден от Google."));
        return std::nullopt;
    }
    if (claims.value(QStringLiteral("aud")).toString() != config.clientId) {
        setError(errorMessage, QStringLiteral("Отговорът е издаден за друго приложение."));
        return std::nullopt;
    }
    // 5 минути толеранс за разлика в часовниците.
    if (qint64(claims.value(QStringLiteral("exp")).toDouble()) + 300 < nowSecs) {
        setError(errorMessage, QStringLiteral("Входът е изтекъл. Опитайте отново."));
        return std::nullopt;
    }

    GoogleUser user;
    user.email = claims.value(QStringLiteral("email")).toString().trimmed().toLower();
    user.name = claims.value(QStringLiteral("name")).toString();

    // email_verified понякога идва като текст "true".
    const QJsonValue verified = claims.value(QStringLiteral("email_verified"));
    if (!(verified.toBool() || verified.toString() == QStringLiteral("true"))) {
        setError(errorMessage, QStringLiteral("Имейлът на акаунта не е потвърден от Google."));
        return std::nullopt;
    }
    // Две проверки: имейлът завършва на @домейна И Google потвърждава (hd),
    // че акаунтът е от Google Workspace на университета (а не например
    // личен акаунт, регистриран с такъв адрес).
    const QString domain = config.allowedDomain.toLower();
    if (!user.email.endsWith(QLatin1Char('@') + domain)
        || claims.value(QStringLiteral("hd")).toString().toLower() != domain) {
        setError(errorMessage, QStringLiteral("Влизането е разрешено само с университетски акаунт (@%1).\n"
                                              "Акаунтът, с който влязохте: %2")
                                   .arg(domain, user.email.isEmpty() ? QStringLiteral("(без имейл)") : user.email));
        return std::nullopt;
    }
    return user;
}

// --- процесът на вход --------------------------------------------------------

GoogleSignIn::GoogleSignIn(GoogleOAuthConfig config, QObject *parent)
    : QObject(parent)
    , m_config(std::move(config))
    , m_openBrowser([](const QUrl &url) { return QDesktopServices::openUrl(url); })
    , m_server(new QTcpServer(this))
    , m_network(new QNetworkAccessManager(this))
    , m_timeout(new QTimer(this))
{
    m_timeout->setSingleShot(true);
    m_timeout->setInterval(5 * 60 * 1000); // 5 минути за вход в браузъра
    connect(m_timeout, &QTimer::timeout, this, [this] {
        finish(std::nullopt, QStringLiteral("Времето за вход изтече. Опитайте отново."));
    });
    connect(m_server, &QTcpServer::newConnection, this, &GoogleSignIn::onNewConnection);
}

GoogleSignIn::~GoogleSignIn() = default;

void GoogleSignIn::setBrowserOpener(std::function<bool(const QUrl &)> opener)
{
    m_openBrowser = std::move(opener);
}

void GoogleSignIn::setTimeoutMs(int ms)
{
    m_timeout->setInterval(ms);
}

void GoogleSignIn::start()
{
    // Порт 0 = операционната система избира свободен порт.
    // QHostAddress::LocalHost = само този компютър, не и мрежата.
    if (!m_server->listen(QHostAddress::LocalHost, 0)) {
        finish(std::nullopt, QStringLiteral("Не може да се стартира локалният сървър за вход:\n%1")
                                 .arg(m_server->errorString()));
        return;
    }
    m_redirectUri = QStringLiteral("http://127.0.0.1:%1/").arg(m_server->serverPort());
    m_state = GoogleAuth::randomToken();
    m_verifier = GoogleAuth::randomToken();
    const QUrl url = GoogleAuth::authorizationUrl(m_config, m_redirectUri, m_state,
                                                  GoogleAuth::codeChallenge(m_verifier));
    m_timeout->start();
    if (!m_openBrowser(url))
        finish(std::nullopt, QStringLiteral("Браузърът не може да бъде отворен."));
}

void GoogleSignIn::cancel()
{
    finish(std::nullopt, QStringLiteral("Входът е отказан."));
}

void GoogleSignIn::onNewConnection()
{
    while (QTcpSocket *socket = m_server->nextPendingConnection()) {
        connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        connect(socket, &QTcpSocket::readyRead, this, [this, socket] { onSocketData(socket); });
    }
}

void GoogleSignIn::onSocketData(QTcpSocket *socket)
{
    // Браузърът изпраща "GET /?code=...&state=... HTTP/1.1" и заглавия.
    // Чакаме края на заглавията (празен ред); пазим се от огромни заявки.
    QByteArray buffer = socket->property("buffer").toByteArray() + socket->readAll();
    if (buffer.size() > 16 * 1024) {
        socket->abort();
        return;
    }
    socket->setProperty("buffer", buffer);
    if (!buffer.contains("\r\n\r\n"))
        return;

    const QList<QByteArray> requestLine = buffer.left(buffer.indexOf("\r\n")).split(' ');
    const QUrl target(QString::fromLatin1(requestLine.value(1)));
    if (requestLine.value(0) != "GET" || target.path() != QStringLiteral("/") || m_codeReceived || m_finished) {
        // Напр. браузърът пита за /favicon.ico.
        reply(socket, 404, QStringLiteral("Няма такава страница."));
        return;
    }

    const QUrlQuery query(target);
    if (query.queryItemValue(QStringLiteral("state")) != m_state) {
        // Чужда или стара заявка - не прекъсваме входа, просто я игнорираме.
        reply(socket, 400, QStringLiteral("Невалидна заявка за вход."));
        return;
    }
    m_codeReceived = true;
    const QString error = query.queryItemValue(QStringLiteral("error"));
    if (!error.isEmpty()) {
        reply(socket, 200, QStringLiteral("Входът е отказан. Можете да затворите този прозорец."));
        finish(std::nullopt, error == QStringLiteral("access_denied")
                                 ? QStringLiteral("Входът е отказан в браузъра.")
                                 : QStringLiteral("Google върна грешка: %1").arg(error));
        return;
    }
    reply(socket, 200, QStringLiteral("Входът е получен. Върнете се в програмата - можете да затворите този прозорец."));
    exchangeCode(query.queryItemValue(QStringLiteral("code"), QUrl::FullyDecoded));
}

void GoogleSignIn::reply(QTcpSocket *socket, int status, const QString &text)
{
    const QByteArray body = QStringLiteral(
        "<!DOCTYPE html><html lang=\"bg\"><head><meta charset=\"utf-8\"><title>Библиотека</title></head>"
        "<body style=\"font-family:sans-serif;text-align:center;margin-top:4em\"><p>%1</p></body></html>")
                                .arg(text.toHtmlEscaped()).toUtf8();
    const QByteArray reason = status == 200 ? "OK" : status == 400 ? "Bad Request" : "Not Found";
    socket->write("HTTP/1.1 " + QByteArray::number(status) + ' ' + reason + "\r\n"
                  "Content-Type: text/html; charset=utf-8\r\n"
                  "Content-Length: " + QByteArray::number(body.size()) + "\r\n"
                  "Connection: close\r\n\r\n" + body);
    socket->disconnectFromHost();
}

void GoogleSignIn::exchangeCode(const QString &code)
{
    QUrlQuery form;
    form.addQueryItem(QStringLiteral("grant_type"), QStringLiteral("authorization_code"));
    form.addQueryItem(QStringLiteral("code"), code);
    form.addQueryItem(QStringLiteral("redirect_uri"), m_redirectUri);
    form.addQueryItem(QStringLiteral("client_id"), m_config.clientId);
    if (!m_config.clientSecret.isEmpty())
        form.addQueryItem(QStringLiteral("client_secret"), m_config.clientSecret);
    form.addQueryItem(QStringLiteral("code_verifier"), m_verifier);

    QNetworkRequest request(m_config.tokenUri);
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
    request.setTransferTimeout(30 * 1000);
    // "+" в кода трябва да се кодира, иначе сървърът го чете като интервал.
    QByteArray body = form.toString(QUrl::FullyEncoded).toUtf8();
    body.replace('+', "%2B");
    QNetworkReply *reply = m_network->post(request, body);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        const QJsonObject json = QJsonDocument::fromJson(reply->readAll()).object();
        if (reply->error() != QNetworkReply::NoError && json.isEmpty()) {
            finish(std::nullopt, QStringLiteral("Няма връзка с Google:\n%1").arg(reply->errorString()));
            return;
        }
        if (json.contains(QStringLiteral("error"))) {
            finish(std::nullopt, QStringLiteral("Google отказа входа: %1")
                                     .arg(json.value(QStringLiteral("error_description")).toString(
                                         json.value(QStringLiteral("error")).toString())));
            return;
        }
        QString error;
        const auto user = GoogleAuth::userFromIdToken(json.value(QStringLiteral("id_token")).toString().toLatin1(),
                                                      m_config, QDateTime::currentSecsSinceEpoch(), &error);
        finish(user, error);
    });
}

void GoogleSignIn::finish(const std::optional<GoogleUser> &user, const QString &error)
{
    if (m_finished)
        return;
    m_finished = true;
    m_timeout->stop();
    m_server->close();
    // Токените от Google не се пазят никъде: трябваше ни само имейлът.
    if (user)
        emit succeeded(*user);
    else
        emit failed(error);
}
