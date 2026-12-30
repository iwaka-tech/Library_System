#pragma once

// Студентското приложение на един компютър, без сървър на университета.
// Ползва го програмата „Студенти“ от готовата папка (docs/gotova-papka.md).
//
// Разликата с LibraryServer (main.cpp) е, че тук няма параметри: портът и
// Google клиентът са в settings.ini в папката с данните, а отговаря само на
// същия компютър.
//
//   [students]
//   port=8090
//   google_client_id=
//
// Докато няма Google клиент, входът е пробен - само с имейл, без парола.

#include "singlerun.h"

#include <QDir>
#include <QString>
#include <QUrl>

#include <memory>

class ApiServer;

class LocalServer
{
public:
    enum class State { Running, AlreadyRunning, Failed };

    // dataFolder - базата, книгите и настройките; webRoot - уеб приложението.
    LocalServer(const QString &dataFolder, QString webRoot);
    ~LocalServer();

    State start(QString *errorMessage);
    // Адресът в браузъра. Верен е и при AlreadyRunning.
    QUrl address() const;
    bool isTrialLogin() const;
    // Прозорецът на вече пуснатото копие излиза напред.
    void showRunning() const;

private:
    QString settingsFile() const { return m_data.filePath(QStringLiteral("settings.ini")); }
    int savedPort() const;

    const QDir m_data;
    const QString m_webRoot;
    const SingleRun m_run;
    std::unique_ptr<ApiServer> m_server;
};
