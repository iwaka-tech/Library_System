#pragma once

// Ключовете за външните услуги (базите данни, ИИ) - от един файл на сървъра
// (server-keys.ini, образец: server/server-keys.example.ini).
//
// Ключовете са на библиотеката и остават на сървъра: не влизат в git, не
// стигат до браузъра на студента и не се показват в съобщенията за грешка.

#include <QDateTime>
#include <QMutex>
#include <QString>

struct SearchKeys
{
    QString scopusKey;        // dev.elsevier.com
    QString scopusToken;      // код на университета от Elsevier - работи и извън мрежата му
    QString webOfScienceKey;  // developer.clarivate.com
    bool proQuestEnabled = true; // няма ключ: ProQuest познава мрежата на университета
    QString proQuestUser;     // само ако сървърът НЕ е в мрежата на университета
    QString proQuestPassword;
    QString pubMedKey;        // по желание: 10 вместо 3 заявки в секунда
    QString openAlexKey;      // openalex.org/settings/api
    // За резюметата на книгите (booksummary.h) - по желание:
    QString openRouterKey;    // ИИ на библиотеката; без него - на студента
    QString webSearchKey;     // Tavily: търсене в целия интернет

    int revision = 0; // расте при всяка промяна на файла
};

// Следи файла: смени ли се, новите ключове важат от следващото търсене -
// без рестартиране на сървъра.
class SearchKeysFile
{
public:
    // openAlexKey: ключът от командния ред (файлът има предимство).
    explicit SearchKeysFile(QString path, QString openAlexKey = {});

    SearchKeys current() const; // може от всяка нишка

private:
    void read() const;

    QString m_path;
    QString m_openAlexKey;
    mutable QMutex m_mutex;
    mutable SearchKeys m_keys;
    mutable QDateTime m_modified;
    mutable qint64 m_size = -1;
};
