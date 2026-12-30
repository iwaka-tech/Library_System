#pragma once

// HTTP сървърът за студентското уеб приложение (а по-късно и за програмата
// на библиотекаря).
//
// Как работи:
//  - cpp-httplib (един .h файл, MIT лиценз) приема заявките, а ги обслужват
//    нишки на Qt (вж. httpserver.h);
//  - цялата работа с базата се прави в ЕДНА отделна нишка ("работник"),
//    защото връзката към базата в Qt може да се ползва само от нишката,
//    която я е отворила. Нишките на заявките "подават" задачата на
//    работника и чакат резултата;
//  - логиката (проверки, заявки) е същата като в настолната програма -
//    Repository класовете от librarycore.

#include "booksources.h"

#include <QString>
#include <QUrl>

#include <functional>
#include <memory>

class ApiServer
{
public:
    struct Options
    {
        QString databasePath;     // файлът на SQLite базата
        QString filesRoot;        // папката с файловете на изданията (FileStore)
        QString webRoot;          // папката на уеб приложението (web/dist); празно = без него
        QString googleClientId;   // OAuth клиент от тип "Web application"
        QString domain = QStringLiteral("trakia-uni.bg");
        QUrl tokenInfoUrl = QUrl(QStringLiteral("https://oauth2.googleapis.com/tokeninfo"));
        // Търсене в световната литература (OpenAlex). Ключът е безплатен
        // (openalex.org/settings/api) и дава собствен дневен лимит.
        QUrl openAlexUrl = QUrl(QStringLiteral("https://api.openalex.org"));
        QString openAlexKey;
        QString openAlexInstitution = QStringLiteral("I173112312"); // Тракийски университет в OpenAlex
        // Търсене на живо в базите (вж. databasesearch.h). Ключовете са във
        // файл, за да може библиотеката да ги сменя без рестарт.
        QString searchKeysFile;
        QString universityName = QStringLiteral("Trakia University"); // както е записан в базите
        QUrl scopusUrl = QUrl(QStringLiteral("https://api.elsevier.com"));
        QUrl webOfScienceUrl = QUrl(QStringLiteral("https://api.clarivate.com/apis/wos-starter/v1"));
        QUrl proQuestUrl = QUrl(QStringLiteral("https://fedsearch.proquest.com"));
        QUrl pubMedUrl = QUrl(QStringLiteral("https://eutils.ncbi.nlm.nih.gov/entrez/eutils"));
        // Откъде се взима материал за резюметата на книгите.
        BookSources::Urls bookSources;
        QString aiBaseUrl;        // само за тестове и разработка: фалшив OpenRouter
        bool devLogin = false;    // вход без Google - САМО за разработка, само от същия компютър
        bool secureCookie = true; // бисквитката само по HTTPS (изключва се за локална разработка)
        int sessionDays = 30;
    };

    explicit ApiServer(Options options);
    ~ApiServer();
    ApiServer(const ApiServer &) = delete;
    ApiServer &operator=(const ApiServer &) = delete;

    // port 0 = свободен порт, избран от системата (за тестовете).
    bool start(const QString &host, int port, QString *errorMessage);
    void stop();
    int port() const;

    // Изпълнява f в нишката на базата и изчаква. Ползва се от тестовете,
    // за да подготвят данни със същата връзка.
    void runInWorker(const std::function<void()> &f);

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};
