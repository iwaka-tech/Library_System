#pragma once

// HTTP сървър, който работи изцяло в нишки на Qt.
//
// httplib си има собствен набор от нишки (std::thread), но с MinGW те не са
// безопасни. В края на нишката паметта на нейните thread_local обекти се
// освобождава, преди да са се изпълнили деструкторите им (грешка 80816 на
// GCC), и те четат освободена памет. Почти винаги минава незабелязано, но
// понякога поврежда чужди данни и сървърът спира без съобщение
// (код 0xC0000374).
//
// Оттук две правила за целия проект:
//  1. Нишките се създават с Qt, без std::thread и std::async. При QThread
//     деструкторите от DLL файловете на Qt все пак се изпълняват навреме, а
//     QRegularExpression държи точно такъв обект.
//  2. В самата програма няма thread_local обекти с деструктор: те закъсняват
//     и при QThread. В httplib имаше три (вж. third_party/cpp-httplib/README.md).
// Пази ги тестът threadsAreSafeWithMinGW.

// cpp-httplib: https://github.com/yhirose/cpp-httplib (MIT лиценз)
#include "httplib.h"

#include <QThread>
#include <QThreadPool>

#include <functional>
#include <memory>

// Нишките, които обслужват заявките.
class RequestThreads final : public httplib::TaskQueue
{
public:
    RequestThreads()
    {
        m_pool.setObjectName(QStringLiteral("requests")); // името се вижда в отладчика
        // Повече от ядрата на процесора: нишката почти винаги чака - браузъра,
        // базата или интернет. Таванът е същият като в httplib.
        m_pool.setMaxThreadCount(int(CPPHTTPLIB_THREAD_POOL_MAX_COUNT));
    }
    bool enqueue(std::function<void()> work) override
    {
        m_pool.start(std::move(work)); // ако всички нишки са заети, чака ред
        return true;
    }
    void shutdown() override { m_pool.waitForDone(); }

private:
    QThreadPool m_pool;
};

class HttpServer : public httplib::Server
{
public:
    HttpServer()
    {
        new_task_queue = [] { return new RequestThreads; };
#ifdef Q_OS_WIN
        // httplib включва SO_REUSEADDR. Под Windows това позволява и на втори
        // сървър да заеме същия порт, а заявките отиват ту при единия, ту при
        // другия. Без него вторият получава грешка „портът е зает“.
        set_socket_options([](socket_t) {});
#endif
    }
    ~HttpServer() override { finish(); }

    // Започва да приема връзки (след bind_...) и се връща, щом е готов.
    void run()
    {
        m_listener.reset(QThread::create([this] { listen_after_bind(); }));
        m_listener->setObjectName(QStringLiteral("listener"));
        m_listener->start();
        wait_until_ready();
    }
    bool isRunning() const { return m_listener != nullptr; }
    // Спира и изчаква започнатите заявки да свършат.
    void finish()
    {
        if (!m_listener)
            return;
        stop();
        m_listener->wait();
        m_listener.reset();
    }

private:
    std::unique_ptr<QThread> m_listener;
};
