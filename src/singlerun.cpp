#include "singlerun.h"

#include <QDir>
#include <QFileInfo>

#ifdef Q_OS_WIN
#include <windows.h>

namespace {

struct WindowSearch
{
    DWORD process = 0;
    HWND found = nullptr;
};

BOOL CALLBACK checkWindow(HWND window, LPARAM data)
{
    auto *search = reinterpret_cast<WindowSearch *>(data);
    DWORD process = 0;
    GetWindowThreadProcessId(window, &process);
    // Главният прозорец се вижда и няма собственик (диалозите имат).
    if (process != search->process || !IsWindowVisible(window) || GetWindow(window, GW_OWNER))
        return TRUE; // следващият
    search->found = window;
    return FALSE; // намерен е - стига толкова
}

} // namespace
#endif

SingleRun::SingleRun(const QString &lockPath)
    : m_lock(lockPath)
{
    QDir().mkpath(QFileInfo(lockPath).absolutePath());
    // Ако папката е само за четене, не спираме тук: програмата обяснява
    // проблема сама, когато не успее да отвори базата.
    m_first = m_lock.tryLock(0) || m_lock.error() != QLockFile::LockFailedError;
}

bool SingleRun::showRunning() const
{
#ifdef Q_OS_WIN
    qint64 process = 0;
    if (!m_lock.getLockInfo(&process, nullptr, nullptr))
        return false;
    WindowSearch search;
    search.process = DWORD(process);
    EnumWindows(checkWindow, reinterpret_cast<LPARAM>(&search));
    if (!search.found)
        return false;
    if (IsIconic(search.found))
        ShowWindow(search.found, SW_RESTORE);
    // Ако в програмата е отворен диалог, напред излиза той.
    SetForegroundWindow(GetLastActivePopup(search.found));
    return true;
#else
    return false;
#endif
}
