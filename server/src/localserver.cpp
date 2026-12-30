#include "localserver.h"

#include "apiserver.h"

#include <QFileInfo>
#include <QHostAddress>
#include <QSettings>
#include <QTcpServer>

#include <utility>

namespace {

constexpr int kFirstPort = 8090;
constexpr int kPortsToTry = 20;

const QString kPort = QStringLiteral("students/port");
const QString kGoogleClient = QStringLiteral("students/google_client_id");

bool isFree(int port)
{
    return QTcpServer().listen(QHostAddress::LocalHost, quint16(port));
}

void setError(QString *errorMessage, const QString &text)
{
    if (errorMessage)
        *errorMessage = text;
}

} // namespace

LocalServer::LocalServer(const QString &dataFolder, QString webRoot)
    : m_data(dataFolder)
    , m_webRoot(std::move(webRoot))
    , m_run(m_data.filePath(QStringLiteral("students.lock")))
{
}

LocalServer::~LocalServer() = default;

LocalServer::State LocalServer::start(QString *errorMessage)
{
    if (!m_run.isFirst())
        return State::AlreadyRunning;
    if (!QFileInfo::exists(QDir(m_webRoot).filePath(QStringLiteral("index.html")))) {
        setError(errorMessage, QStringLiteral("Липсва уеб приложението:\n%1").arg(QDir::toNativeSeparators(m_webRoot)));
        return State::Failed;
    }

    // Първо портът от миналия път. Браузърът пази входа и изтеглените книги за
    // точния адрес, затова без нужда той не се сменя.
    const int preferred = savedPort();
    int port = preferred;
    while (!isFree(port)) {
        if (++port == preferred + kPortsToTry) {
            setError(errorMessage, QStringLiteral("Портовете от %1 до %2 са заети от други програми.").arg(preferred).arg(port - 1));
            return State::Failed;
        }
    }

    ApiServer::Options options;
    options.databasePath = m_data.filePath(QStringLiteral("library.db"));
    options.filesRoot = m_data.filePath(QStringLiteral("files"));
    options.webRoot = m_webRoot;
    options.searchKeysFile = m_data.filePath(QStringLiteral("server-keys.ini"));
    options.googleClientId = QSettings(settingsFile(), QSettings::IniFormat).value(kGoogleClient).toString().trimmed();
    options.devLogin = options.googleClientId.isEmpty();
    options.secureCookie = false; // http://localhost, а не HTTPS
    auto server = std::make_unique<ApiServer>(std::move(options));
    if (!server->start(QStringLiteral("127.0.0.1"), port, errorMessage))
        return State::Failed;
    m_server = std::move(server);
    if (port != preferred || !QSettings(settingsFile(), QSettings::IniFormat).contains(kPort))
        QSettings(settingsFile(), QSettings::IniFormat).setValue(kPort, port);
    return State::Running;
}

QUrl LocalServer::address() const
{
    // localhost, а не 127.0.0.1: само него Google приема без HTTPS.
    return QUrl(QStringLiteral("http://localhost:%1/").arg(m_server ? m_server->port() : savedPort()));
}

bool LocalServer::isTrialLogin() const
{
    return QSettings(settingsFile(), QSettings::IniFormat).value(kGoogleClient).toString().trimmed().isEmpty();
}

void LocalServer::showRunning() const
{
    m_run.showRunning();
}

int LocalServer::savedPort() const
{
    const int port = QSettings(settingsFile(), QSettings::IniFormat).value(kPort).toInt();
    return port >= 1024 && port <= 65535 - kPortsToTry ? port : kFirstPort;
}
