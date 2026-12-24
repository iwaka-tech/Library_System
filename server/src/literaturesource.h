#pragma once

// Една база с научна литература, в която сървърът търси през официалния ѝ
// програмен достъп (API): Scopus, Web of Science, ProQuest, PubMed.
//
// Базите се различават по всичко - адрес, ключ, език на заявките, вид на
// отговора (JSON или XML). Общото е тук, а всяка има свой файл
// (scopussource.cpp, webofsciencesource.cpp, ...). Нова база = нов файл с
// клас и един ред в DatabaseSearch.

#include "httpfetcher.h"
#include "searchkeys.h"
#include "searchquery.h"

#include <QFlags>
#include <QJsonArray>
#include <QJsonObject>
#include <QUrl>
#include <QUrlQuery>

#include <functional>
#include <memory>
#include <optional>

// Една публикация. Всяка база я попълва от своя отговор, а toJson() я прави
// безопасна за показване (без HTML, само http/https връзки).
struct FoundWork
{
    QString id;
    QString title;
    QStringList authors;
    bool moreAuthors = false;
    bool firstAuthorOnly = false; // Scopus дава само първия автор
    int year = 0;
    QString venue;       // списание, книга или издател
    QString type;        // вж. publicationTypes(); празно = друго
    QString language;
    QString doi;
    int citedBy = 0;     // 0 = няма или базата не казва
    bool openAccess = false;
    QString fullTextUrl;
    QString abstract;
    QString url;         // записът в самата база

    QJsonObject toJson() const;
};

struct SourceError
{
    // Защо няма резултати: "not_ready" (няма ключ), "network" (извън мрежата
    // на университета), "key", "limit", "filters" (не може да спази филтър),
    // "query" (не разбира заявката), "down" (не отговаря).
    QString code;
    QString message; // за студента
};

class LiteratureSource
{
public:
    // Какво може да спазва базата. Ако студентът е избрал филтър, който тя
    // няма, не показваме нефилтрирани резултати - казваме защо я няма.
    enum Filter {
        Types = 0x01,
        Years = 0x02,
        Languages = 0x04,
        Fields = 0x08,
        OpenAccess = 0x10,
        University = 0x20,
        MostCited = 0x40, // подредба "най-цитирани"
        AllFilters = 0x7f,
    };
    Q_DECLARE_FLAGS(Filters, Filter)

    struct Request
    {
        QUrl url;
        HttpFetcher::Headers headers;
        QByteArray body; // празно = GET
    };
    // Изпраща заявката (с изчакване на реда си - вж. DatabaseSearch).
    using Fetch = std::function<HttpFetcher::Result(const Request &)>;

    struct Page
    {
        double total = 0;
        QJsonArray results;
    };

    virtual ~LiteratureSource() = default;
    virtual QString key() const = 0;  // в адреса на нашето API: /search/db/scopus
    virtual QString name() const = 0; // както я познава студентът
    virtual QString host() const = 0; // "scopus.com" - свързва я със списъка на библиотекаря
    virtual Filters filters() const = 0;
    virtual QStringList types() const = 0; // видовете, които различава
    virtual bool ready(const SearchKeys &keys) const = 0; // има ли нужния ключ
    // Най-малкото време между две заявки според правилата на базата.
    virtual int intervalMs(const SearchKeys &keys) const = 0;
    virtual std::optional<Page> search(const SearchQuery &query, const SearchKeys &keys, const Fetch &fetch,
                                       SourceError *error) const = 0;

protected:
    // Записва грешката и връща "няма резултат".
    static std::nullopt_t fail(SourceError *error, const char *code, const QString &message);
    // Грешките, които са еднакви при всички бази: лимит, няма отговор...
    static std::nullopt_t failHttp(SourceError *error, const QString &name, const HttpFetcher::Result &r);
};
Q_DECLARE_OPERATORS_FOR_FLAGS(LiteratureSource::Filters)

// Всяка база е в свой .cpp файл; оттук се вижда само как се създава.
std::unique_ptr<LiteratureSource> makeScopusSource(const QUrl &baseUrl, const QString &university);
std::unique_ptr<LiteratureSource> makeWebOfScienceSource(const QUrl &baseUrl, const QString &university);
std::unique_ptr<LiteratureSource> makeProQuestSource(const QUrl &baseUrl);
std::unique_ptr<LiteratureSource> makePubMedSource(const QUrl &baseUrl, const QString &university);

// --- общи помощници -------------------------------------------------------

// Добавя параметър към адрес. QUrlQuery оставя "+" както е, а сървърите го
// четат като интервал ("c++" ставаше "c") - затова кодираме сами.
void addParam(QUrlQuery &query, const char *name, const QString &value);

// Само http/https: "javascript:" и подобни не стигат до браузъра.
QString safeUrl(const QString &url);
// Заглавията понякога съдържат HTML (<i>, &amp;) - остава чист текст.
QString plainText(QString s);
// "10.1/x", "doi:10.1/x" или цяла връзка -> https://doi.org/10.1/x
QString doiUrl(const QString &doi);
