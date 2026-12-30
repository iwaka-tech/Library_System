#pragma once

// Какво пише в интернет за една книга - материалът, от който ИИ прави
// краткото ѝ резюме (вж. booksummary.h).
//
// Пита се едновременно на няколко места:
//  - Уикипедия, на езика на заглавието (безплатно, без ключ);
//  - Open Library - описания на книги (безплатно, без ключ);
//  - целия интернет през Tavily - само ако библиотеката има ключ ([web] в
//    server-keys.ini; 1000 търсения на месец са безплатни).
// Към тях се добавя описанието от каталога, ако библиотекарят е написал такова.
//
// Най-важното е да не се сбърка книгата: „Органична химия“ е учебник, но и
// наука, а „Под игото“ - роман, но и три филма. Затова всеки източник трябва
// да съдържа и заглавието, и фамилията на автора.

#include "edition.h"
#include "httpfetcher.h"
#include "searchcache.h"
#include "searchkeys.h"

#include <QList>
#include <QString>

struct BookText
{
    QString name; // „Уикипедия“, „helikon.bg“...
    QString url;  // празно = описанието в каталога
    QString text;
};

class BookSources
{
public:
    struct Urls
    {
        QString wikipedia = QStringLiteral("https://%1.wikipedia.org/w/api.php"); // %1 = "bg" или "en"
        QString openLibrary = QStringLiteral("https://openlibrary.org");
        QString webSearch = QStringLiteral("https://api.tavily.com/search");
    };
    struct Found
    {
        QList<BookText> texts;
        bool complete = true; // false = някой не отговори; друг път може да има повече
    };

    BookSources(const HttpFetcher &fetcher, const SearchKeysFile &keys, Urls urls);

    // Чака интернет няколко секунди - да не се вика от нишката на базата.
    Found find(const Edition &book) const;

private:
    // Какво търсим - извлечено от данните в каталога.
    struct Wanted
    {
        QString title;   // без подзаглавието и скобите
        QString key;     // заглавието за сравняване: малки букви, без препинателни знаци
        QString surname; // на първия автор; празно = неизвестен
        QString isbn;
        QString language; // на заглавието: "bg" или "en"
    };
    static Wanted wantedFrom(const Edition &book);

    Found search(const Wanted &wanted) const;
    QUrl wikipediaUrl(const QString &language, const QList<QPair<QString, QString>> &parameters) const;
    // Номерът и заглавието на статията за книгата. 0 = няма такава.
    static QPair<qint64, QString> pickArticle(const QJsonObject &answer, const Wanted &wanted);
    // Адресът на книгата в Open Library ("/works/OL45804W"). Празно = няма я.
    static QString pickWork(const QJsonObject &answer, const Wanted &wanted);
    static QList<BookText> pickPages(const QJsonObject &answer, const Wanted &wanted);

    const HttpFetcher &m_fetcher;
    const SearchKeysFile &m_keys;
    Urls m_urls;
    mutable SearchCache m_cache;
};
