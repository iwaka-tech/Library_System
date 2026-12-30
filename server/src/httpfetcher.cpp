#include "httpfetcher.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>

HttpFetcher::HttpFetcher()
{
    m_thread.setObjectName(QStringLiteral("network"));
    m_context = new QObject;
    m_context->moveToThread(&m_thread);
    QObject::connect(&m_thread, &QThread::finished, m_context, &QObject::deleteLater);
    m_thread.start();
    // QNetworkAccessManager трябва да се създаде в нишката, в която ще работи.
    QMetaObject::invokeMethod(m_context, [this] { m_network = new QNetworkAccessManager(m_context); },
                              Qt::BlockingQueuedConnection);
}

HttpFetcher::~HttpFetcher()
{
    m_thread.quit();
    m_thread.wait();
}

HttpFetcher::Pending HttpFetcher::start(const QUrl &url, int timeoutMs) const
{
    // "Обещание" за резултат: мрежовата нишка го изпълва, а Pending::result()
    // го чака. shared_ptr - ако се откажем да чакаме, обещанието живее,
    // докато мрежовата нишка приключи.
    auto promise = std::make_shared<std::promise<Result>>();
    Pending pending;
    pending.m_answer = promise->get_future();
    // Резерва за всеки случай: малко над времето на самата заявка.
    pending.m_giveUpAt = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs + 2000);

    QMetaObject::invokeMethod(m_context, [this, url, timeoutMs, promise] {
        QNetworkRequest request(url);
        request.setTransferTimeout(timeoutMs);
        request.setHeader(QNetworkRequest::UserAgentHeader, QByteArrayLiteral("LibrarySystem/1.0"));
        QNetworkReply *reply = m_network->get(request);
        QObject::connect(reply, &QNetworkReply::finished, reply, [reply, promise] {
            Result r;
            r.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            r.body = reply->readAll();
            if (r.status == 0)
                r.error = reply->errorString();
            promise->set_value(r);
            reply->deleteLater();
        });
    }, Qt::QueuedConnection);
    return pending;
}

HttpFetcher::Result HttpFetcher::Pending::result()
{
    if (m_answer.wait_until(m_giveUpAt) != std::future_status::ready)
        return Result{0, {}, QStringLiteral("Изтече времето за отговор.")};
    return m_answer.get();
}

std::shared_ptr<HttpStream> HttpFetcher::open(const QUrl &url, const Headers &headers, const QByteArray &body,
                                              int timeoutMs) const
{
    auto stream = std::make_shared<HttpStream>();
    QMetaObject::invokeMethod(m_context, [this, url, headers, body, timeoutMs, stream] {
        QNetworkRequest request(url);
        request.setTransferTimeout(timeoutMs);
        request.setHeader(QNetworkRequest::UserAgentHeader, QByteArrayLiteral("LibrarySystem/1.0"));
        // В заглавията има чужд ключ - не бива да стигне до друг адрес.
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
        for (const auto &h : headers)
            request.setRawHeader(h.first, h.second);
        QNetworkReply *reply = body.isEmpty() ? m_network->get(request) : m_network->post(request, body);
        stream->m_reply = reply;

        // Прехвърля пристигналото в буфера и събужда чакащия.
        const auto pump = [reply, stream] {
            {
                std::lock_guard<std::mutex> lock(stream->m_mutex);
                if (const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()) {
                    stream->m_status = status;
                    stream->m_hasStatus = true;
                }
                if (reply->isOpen()) // след abort() вече е затворен
                    stream->m_buffer += reply->readAll();
            }
            stream->m_changed.notify_all();
        };
        QObject::connect(reply, &QNetworkReply::readyRead, reply, pump);
        QObject::connect(reply, &QNetworkReply::finished, reply, [reply, stream, pump] {
            pump();
            {
                std::lock_guard<std::mutex> lock(stream->m_mutex);
                if (reply->error() != QNetworkReply::NoError)
                    stream->m_error = reply->errorString();
                stream->m_hasStatus = true;
                stream->m_finished = true;
            }
            stream->m_reply = nullptr;
            stream->m_changed.notify_all();
            reply->deleteLater();
        });
    }, Qt::QueuedConnection);
    return stream;
}

HttpFetcher::Result HttpFetcher::request(const QUrl &url, const Headers &headers, const QByteArray &body,
                                         int timeoutMs) const
{
    const auto stream = open(url, headers, body, timeoutMs);
    Result r;
    r.status = stream->waitForStatus();
    r.body = stream->readAll();
    r.error = stream->error();
    return r;
}

void HttpFetcher::abort(const std::shared_ptr<HttpStream> &stream) const
{
    QMetaObject::invokeMethod(m_context, [stream] {
        if (stream->m_reply)
            stream->m_reply->abort();
    }, Qt::QueuedConnection);
}

int HttpStream::waitForStatus()
{
    std::unique_lock<std::mutex> lock(m_mutex);
    // Без собствено време: мрежовата нишка винаги приключва заявката
    // (setTransferTimeout) и тогава m_hasStatus става true.
    m_changed.wait(lock, [this] { return m_hasStatus; });
    return m_status;
}

HttpStream::Read HttpStream::read(QByteArray *data, int waitMs)
{
    std::unique_lock<std::mutex> lock(m_mutex);
    m_changed.wait_for(lock, std::chrono::milliseconds(waitMs), [this] { return !m_buffer.isEmpty() || m_finished; });
    if (!m_buffer.isEmpty()) {
        *data = m_buffer;
        m_buffer.clear();
        return Read::Data;
    }
    return m_finished ? Read::End : Read::Nothing;
}

QByteArray HttpStream::readAll()
{
    std::unique_lock<std::mutex> lock(m_mutex);
    m_changed.wait(lock, [this] { return m_finished; });
    QByteArray all;
    all.swap(m_buffer);
    return all;
}

QString HttpStream::error() const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_error;
}
