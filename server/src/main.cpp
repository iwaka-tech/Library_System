// LibraryServer - сървърът на дигиталната библиотека.
//
// Пример (разработка, на същия компютър):
//   LibraryServer --dev --web ../web/dist
// и в браузъра: http://127.0.0.1:8080
//
// По подразбиране ползва СЪЩАТА база и файлове като програмата на
// библиотекаря (%APPDATA%\LibrarySystem) - каченото там веднага се вижда
// от студентите.

#include "apiserver.h"
#include "database.h"
#include "filestore.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QTextStream>

#include <csignal>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

int main(int argc, char *argv[])
{
#ifdef Q_OS_WIN
    SetConsoleOutputCP(CP_UTF8); // кирилица в конзолата
#endif
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("LibrarySystem")); // същата папка с данни

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Сървър на дигиталната библиотека"));
    parser.addHelpOption();
    QCommandLineOption host(QStringLiteral("host"), QStringLiteral("Адрес за слушане."), QStringLiteral("host"),
                            QStringLiteral("127.0.0.1"));
    QCommandLineOption port(QStringLiteral("port"), QStringLiteral("Порт."), QStringLiteral("port"),
                            QStringLiteral("8080"));
    QCommandLineOption db(QStringLiteral("db"), QStringLiteral("Файл на базата."), QStringLiteral("file"),
                          Database::defaultFilePath());
    QCommandLineOption files(QStringLiteral("files"), QStringLiteral("Папка с файловете на изданията."),
                             QStringLiteral("dir"), FileStore::defaultRoot());
    QCommandLineOption web(QStringLiteral("web"), QStringLiteral("Папка на уеб приложението (web/dist)."),
                           QStringLiteral("dir"));
    QCommandLineOption google(QStringLiteral("google-client-id"),
                              QStringLiteral("Google OAuth клиент (Web application). Или LIBRARY_GOOGLE_CLIENT_ID."),
                              QStringLiteral("id"), qEnvironmentVariable("LIBRARY_GOOGLE_CLIENT_ID"));
    QCommandLineOption openAlex(QStringLiteral("openalex-key"),
                                QStringLiteral("Безплатен ключ за OpenAlex (openalex.org/settings/api). Или LIBRARY_OPENALEX_KEY."),
                                QStringLiteral("key"), qEnvironmentVariable("LIBRARY_OPENALEX_KEY"));
    QCommandLineOption keys(QStringLiteral("keys"),
                            QStringLiteral("Файл с ключовете за Scopus, Web of Science... "
                                           "(образец: server/server-keys.example.ini). "
                                           "По подразбиране: server-keys.ini до файла на базата."),
                            QStringLiteral("file"));
    QCommandLineOption dev(QStringLiteral("dev"),
                           QStringLiteral("Режим за разработка: вход без Google (само от този компютър), "
                                          "бисквитка и по HTTP."));
    QCommandLineOption aiUrl(QStringLiteral("ai-url"),
                             QStringLiteral("Само с --dev: фалшив OpenRouter за проби (server/tools/fake-ai.mjs)."),
                             QStringLiteral("url"));
    parser.addOptions({host, port, db, files, web, google, openAlex, keys, dev, aiUrl});
    parser.process(app);

    ApiServer::Options options;
    options.databasePath = parser.value(db);
    options.filesRoot = parser.value(files);
    options.webRoot = parser.value(web);
    options.googleClientId = parser.value(google);
    options.openAlexKey = parser.value(openAlex);
    options.searchKeysFile = parser.isSet(keys)
        ? parser.value(keys)
        : QFileInfo(options.databasePath).dir().filePath(QStringLiteral("server-keys.ini"));
    options.devLogin = parser.isSet(dev);
    if (options.devLogin)
        options.aiBaseUrl = parser.value(aiUrl);
    options.secureCookie = !parser.isSet(dev);

    QTextStream out(stdout);
    ApiServer server(options);
    QString error;
    if (!server.start(parser.value(host), parser.value(port).toInt(), &error)) {
        out << "Грешка: " << error << Qt::endl;
        return 1;
    }
    out << "Сървърът работи на http://" << parser.value(host) << ':' << server.port() << Qt::endl
        << "База: " << options.databasePath << Qt::endl;
    if (options.devLogin)
        out << "ВНИМАНИЕ: режим за разработка (--dev) - вход без Google. Не го ползвайте онлайн." << Qt::endl;
    if (options.googleClientId.isEmpty())
        out << "Входът с Google е изключен (няма --google-client-id)." << Qt::endl;
    out << "Ключове за базите данни: " << options.searchKeysFile
        << (QFileInfo::exists(options.searchKeysFile) ? "" : " (няма такъв файл - без Scopus и Web of Science)") << Qt::endl;
    out << "Ctrl+C за спиране." << Qt::endl;

    std::signal(SIGINT, [](int) { QMetaObject::invokeMethod(qApp, &QCoreApplication::quit, Qt::QueuedConnection); });
    const int result = app.exec();
    server.stop();
    return result;
}
