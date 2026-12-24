#pragma once

// Временна памет за отговорите на външните бази: едно и също търсене от
// много студенти струва само една заявка.
//
// Само в паметта и само за кратко. Базите разрешават точно това (Elsevier:
// "non-permanent caching"), но не и да си правим свое копие на данните им.

#include <QDateTime>
#include <QHash>
#include <QJsonObject>
#include <QMutex>
#include <QMutexLocker>
#include <QString>

#include <iterator>
#include <optional>

class SearchCache
{
public:
    SearchCache(int maxAgeSeconds, int maxEntries)
        : m_maxAge(maxAgeSeconds)
        , m_maxEntries(maxEntries)
    {
    }

    std::optional<QJsonObject> find(const QString &key) const
    {
        QMutexLocker lock(&m_mutex); // заявките идват от много нишки
        const auto it = m_entries.constFind(key);
        if (it == m_entries.constEnd() || isOld(*it))
            return std::nullopt;
        return it->value;
    }

    // mayEvict = false: записва се само ако има място (за по-маловажни данни).
    void insert(const QString &key, const QJsonObject &value, bool mayEvict = true)
    {
        QMutexLocker lock(&m_mutex);
        if (m_entries.size() >= m_maxEntries) {
            if (!mayEvict)
                return;
            // Първо махаме остарелите, а ако пак е пълно - най-старото.
            for (auto it = m_entries.begin(); it != m_entries.end();)
                it = isOld(*it) ? m_entries.erase(it) : std::next(it);
            if (m_entries.size() >= m_maxEntries) {
                auto oldest = m_entries.begin();
                for (auto it = m_entries.begin(); it != m_entries.end(); ++it)
                    if (it->storedAt < oldest->storedAt)
                        oldest = it;
                m_entries.erase(oldest);
            }
        }
        m_entries.insert(key, Entry{value, QDateTime::currentDateTimeUtc()});
    }

private:
    struct Entry
    {
        QJsonObject value;
        QDateTime storedAt;
    };
    bool isOld(const Entry &e) const { return e.storedAt.secsTo(QDateTime::currentDateTimeUtc()) >= m_maxAge; }

    int m_maxAge;
    int m_maxEntries;
    mutable QMutex m_mutex;
    QHash<QString, Entry> m_entries;
};
