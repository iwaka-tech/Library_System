#pragma once

// Вход с Google акаунт (OAuth 2.0 за настолни приложения).
//
// Как работи (накратко):
//  1. Програмата отваря браузъра на страницата за вход на Google.
//  2. Потребителят влиза с университетския си акаунт.
//  3. Google пренасочва браузъра към http://127.0.0.1:<порт>/ - малък
//     сървър, който програмата е пуснала само на този компютър, и
//     подава еднократен "код".
//  4. Програмата разменя кода за id_token директно с Google (по HTTPS).
//     В id_token Google е записал имейла на потребителя.
//  5. Проверяваме, че имейлът е от домейна на университета.
//
// Защити: PKCE (кодът е безполезен без тайната code_verifier, която
// никога не напуска програмата), state (отговорът е на нашата заявка,
// а не на чужда), сървърът слуша само на 127.0.0.1.
// Паролата на потребителя се въвежда само в сайта на Google -
// програмата никога не я вижда.

#include <QMetaType>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QUrl>

#include <functional>
#include <optional>

class QNetworkAccessManager;
class QTcpServer;
class QTcpSocket;
class QTimer;

// Настройки от файла google_oauth.json (не е в git - вж. docs/google-login.md).
struct GoogleOAuthConfig
{
    QString clientId;
    QString clientSecret; // при настолни приложения Google не го смята за тайна,
                          // но все пак не го качваме в публично хранилище
    QString allowedDomain = QStringLiteral("trakia-uni.bg");
    QUrl authUri{QStringLiteral("https://accounts.google.com/o/oauth2/v2/auth")};
    QUrl tokenUri{QStringLiteral("https://oauth2.googleapis.com/token")};

    // %APPDATA%/LibrarySystem/google_oauth.json
    static QString defaultFilePath();
    static std::optional<GoogleOAuthConfig> load(const QString &path, QString *errorMessage);
};

struct GoogleUser
{
    QString email;
    QString name;
};

Q_DECLARE_METATYPE(GoogleUser) // за да се предава в сигнали и QSignalSpy

// Чисти функции без мрежа - за да се тестват поотделно.
namespace GoogleAuth {

// Случаен низ от 43 знака (A-Z a-z 0-9 - _) за code_verifier и state.
QString randomToken();
// PKCE, метод S256: BASE64URL(SHA256(verifier)) без "=" накрая (RFC 7636).
QString codeChallenge(const QString &verifier);
QUrl authorizationUrl(const GoogleOAuthConfig &config, const QString &redirectUri,
                      const QString &state, const QString &challenge);
// Проверява съдържанието на id_token и връща потребителя.
// nowSecs - текущото време (секунди от 1970), подава се отвън заради тестовете.
std::optional<GoogleUser> userFromIdToken(const QByteArray &idToken, const GoogleOAuthConfig &config,
                                          qint64 nowSecs, QString *errorMessage);

} // namespace GoogleAuth

// Един опит за вход. start() -> succeeded() или failed().
class GoogleSignIn : public QObject
{
    Q_OBJECT

public:
    explicit GoogleSignIn(GoogleOAuthConfig config, QObject *parent = nullptr);
    ~GoogleSignIn() override;

    // Как се отваря браузърът. По подразбиране QDesktopServices::openUrl;
    // тестовете го заменят с "фалшив браузър".
    void setBrowserOpener(std::function<bool(const QUrl &)> opener);
    void setTimeoutMs(int ms);

    void start();
    void cancel();

signals:
    void succeeded(const GoogleUser &user);
    void failed(const QString &message);

private:
    void onNewConnection();
    void onSocketData(QTcpSocket *socket);
    void exchangeCode(const QString &code);
    void finish(const std::optional<GoogleUser> &user, const QString &error);
    static void reply(QTcpSocket *socket, int status, const QString &text);

    GoogleOAuthConfig m_config;
    std::function<bool(const QUrl &)> m_openBrowser;
    QTcpServer *m_server = nullptr;
    QNetworkAccessManager *m_network = nullptr;
    QTimer *m_timeout = nullptr;
    QString m_redirectUri;
    QString m_state;
    QString m_verifier;
    bool m_codeReceived = false;
    bool m_finished = false;
};
