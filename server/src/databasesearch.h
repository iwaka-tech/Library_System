#pragma once

// Търсене на живо в базите на университета (Scopus, Web of Science,
// ProQuest) и в PubMed - през нашия сървър.
//
// Входът с Google НЕ отваря тези бази: те познават университета по ключ или
// по мрежата му, а не студента. Затова търси сървърът - с ключовете на
// библиотеката (searchkeys.h), а студентът вижда резултатите в
// приложението. Входът доказва, че той е от университета - без това базите
// не разрешават да му показваме резултатите си.
//
// Тук е общото: готова ли е базата, спазва ли избраните филтри, редът на
// заявките, временната памет и паузата след отказ. Как се говори с всяка
// база - в нейния клас (literaturesource.h).

#include "literaturesource.h"
#include "searchcache.h"

#include <QMutex>

#include <chrono>
#include <vector>

class DatabaseSearch
{
public:
    DatabaseSearch(const HttpFetcher &fetcher, const SearchKeysFile &keys,
                   std::vector<std::unique_ptr<LiteratureSource>> sources);

    // За уеб приложението: [{key, name, ready, filters, types}].
    QJsonArray sources() const;
    static QJsonObject describe(const QString &key, const QString &name, bool ready, LiteratureSource::Filters filters,
                                const QStringList &types);

    // Коя база отговаря на адрес от списъка на библиотекаря
    // ("https://www.scopus.com/" -> "scopus"); празно = не търсим в нея.
    QString keyForUrl(const QString &url) const;

    // {source, total, page, pageSize, results: [...]} или nullopt и причина.
    std::optional<QJsonObject> search(const QString &key, const SearchQuery &query, SourceError *error) const;

private:
    struct Entry
    {
        std::unique_ptr<LiteratureSource> source;
        QMutex mutex; // пази полетата долу: заявките идват от много нишки
        std::chrono::steady_clock::time_point nextStart;   // кога може да тръгне следващата заявка
        std::chrono::steady_clock::time_point pausedUntil; // базата е отказала - не я питаме дотогава
        SourceError pauseReason;
        int pauseRevision = -1; // смени ли се файлът с ключове, паузата отпада
    };
    static bool waitTurn(Entry &entry, int intervalMs);

    const HttpFetcher &m_fetcher;
    const SearchKeysFile &m_keys;
    std::vector<std::unique_ptr<Entry>> m_entries;
    mutable SearchCache m_cache;
};
