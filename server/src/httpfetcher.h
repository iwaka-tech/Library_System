#pragma once

// HTTP заявки към външни услуги (Google, базите данни, ИИ) от сървъра.
//
// Защо отделна нишка: нишката на базата обслужва ВСИЧКИ заявки една по
// една. Ако там чакаме Google или OpenAlex по няколко секунди, всички
// студенти чакат с нас. Затова мрежата има своя нишка с цикъл на
// събитията, а QNetworkAccessManager в нея води много заявки наведнъж.
// get() може да се вика от всяка нишка (освен самата мрежова): изпраща
// заявката и чака само собствения си отговор. start() само я изпраща - така
// една нишка пуска няколко заявки заедно и после събира отговорите.

#include <QByteArray>
#include <QList>
#include <QPair>
#include <QString>
#include <QThread>
#include <QUrl>

#include <chrono>
#include <condition_variable>
#include <future>
#include <memory>
#include <mutex>

class QNetworkAccessManager;
class QNetworkReply;

// Отговор, който идва на части (ИИ пише дума по дума). Мрежовата нишка
// добавя пристигналото в буфера, а нишката на заявката го чете оттам -
// схемата "производител - потребител" с условна променлива.
class HttpStream
{
public:
    // Чака началото на отговора. HTTP код; 0 = няма връзка или изтекло време.
    int waitForStatus();
    enum class Read { Data, Nothing, End };
    // До waitMs чака нови данни. Nothing = още няма (не е край!).
    Read read(QByteArray *data, int waitMs);
    // Всичко до края (за кратки отговори).
    QByteArray readAll();
    QString error() const;

private:
    friend class HttpFetcher;
    mutable std::mutex m_mutex;
    std::condition_variable m_changed;
    QByteArray m_buffer;
    QString m_error;
    int m_status = 0;
    bool m_hasStatus = false;
    bool m_finished = false;
    QNetworkReply *m_reply = nullptr; // пипа се само от мрежовата нишка
};

class HttpFetcher
{
public:
    struct Result
    {
        int status = 0;     // HTTP код; 0 = няма отговор (няма мрежа, изтекло време)
        QByteArray body;
        QString error;      // описание при status == 0
        bool ok() const { return status >= 200 && status < 300; }
    };

    HttpFetcher();
    ~HttpFetcher();
    HttpFetcher(const HttpFetcher &) = delete;
    HttpFetcher &operator=(const HttpFetcher &) = delete;

    // Изпратена заявка, чийто отговор още не сме взели.
    class Pending
    {
    public:
        Result result(); // чака отговора; вика се веднъж

    private:
        friend class HttpFetcher;
        std::future<Result> m_answer;
        std::chrono::steady_clock::time_point m_giveUpAt;
    };
    Pending start(const QUrl &url, int timeoutMs) const;
    Result get(const QUrl &url, int timeoutMs) const { return start(url, timeoutMs).result(); }

    using Headers = QList<QPair<QByteArray, QByteArray>>;
    // Изпраща заявка и веднага връща потока на отговора. Празно body = GET.
    // timeoutMs е най-дългата тишина, а не общото време.
    std::shared_ptr<HttpStream> open(const QUrl &url, const Headers &headers, const QByteArray &body,
                                     int timeoutMs) const;
    // Същото, но чака целия отговор (търсене в база, която иска ключ).
    Result request(const QUrl &url, const Headers &headers, const QByteArray &body, int timeoutMs) const;
    // Прекъсва заявката (студентът е затворил страницата).
    void abort(const std::shared_ptr<HttpStream> &stream) const;

private:
    QThread m_thread;
    QObject *m_context = nullptr;              // живее в m_thread
    QNetworkAccessManager *m_network = nullptr; // също
};
