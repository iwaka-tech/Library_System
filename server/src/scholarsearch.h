#pragma once

// Търсене в световната научна литература чрез OpenAlex
// (https://openalex.org) - свободен каталог на ~250 млн. публикации,
// който покрива голяма част от индексираното в Scopus и Web of Science.
//
// Сървърът превежда отговора на OpenAlex в наш, по-прост вид (нужните
// полета, безопасни връзки) и го пази в паметта за няколко часа: едно и
// също търсене от много студенти струва само една заявка към OpenAlex.

#include "literaturesource.h"
#include "searchcache.h"

class ScholarSearch
{
public:
    // institutionId - университетът в OpenAlex (за "само от нашия университет").
    ScholarSearch(const HttpFetcher &fetcher, const SearchKeysFile &keys, QUrl baseUrl, QString institutionId);

    // {total, page, results: [...], facets: {type, field}} или nullopt и
    // причина. Броячите (facets) са само на първа страница.
    std::optional<QJsonObject> search(const SearchQuery &query, SourceError *error) const;

    // Една публикация от OpenAlex -> нашия вид.
    static QJsonObject normalize(const QJsonObject &work);
    // OpenAlex пази резюмето като "дума -> позиции"; сглобяваме текста.
    static QString abstractFromInvertedIndex(const QJsonObject &index);

private:
    // Филтрите като текст за OpenAlex. without = кой филтър да се пропусне:
    // броячите на "вид" се смятат БЕЗ филтъра по вид, иначе след избор на
    // "Статия" всички други видове биха показвали 0 и не могат да се добавят.
    QString filterString(const SearchQuery &query, const QString &without = {}) const;
    QUrl requestUrl(const SearchQuery &query, const QString &apiKey, const QString &groupBy = {}) const;

    // Един брояч: startFacet изпраща заявката, finishFacet чака отговора.
    // Между двете тръгват и другите заявки - така всички вървят заедно.
    struct Facet
    {
        QString name;    // "type" или "field"
        QString groupBy; // как се казва това поле в OpenAlex
        QString cacheKey;
        std::optional<QJsonArray> counts; // има го още в началото, ако е в кеша
        HttpFetcher::Pending request;
    };
    Facet startFacet(const SearchQuery &query, const QString &apiKey, const QString &name,
                     const QString &groupBy) const;
    void finishFacet(Facet &facet) const;

    const HttpFetcher &m_fetcher;
    const SearchKeysFile &m_keys;
    QUrl m_baseUrl;
    QString m_institutionId;
    mutable SearchCache m_cache;
};
