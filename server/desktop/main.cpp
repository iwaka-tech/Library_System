// „Студенти“ - студентското приложение на един компютър: пуска сървъра и
// отваря приложението в браузъра. За истинския сървър на университета е
// LibraryServer (server/src/main.cpp).

#include "bulgarian.h"
#include "datafolder.h"
#include "localserver.h"
#include "studentswindow.h"

#include <QApplication>
#include <QDesktopServices>
#include <QDir>
#include <QMessageBox>
#include <QTimer>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("LibrarySystem")); // същите данни като програмата на библиотекаря
    useBulgarianQt();

    LocalServer server(DataFolder::path(), QDir(QApplication::applicationDirPath()).filePath(QStringLiteral("web")));
    QString error;
    switch (server.start(&error)) {
    case LocalServer::State::Running:
        break;
    case LocalServer::State::AlreadyRunning: // второ щракване: само пак отваряме браузъра
        server.showRunning();
        QDesktopServices::openUrl(server.address());
        return 0;
    case LocalServer::State::Failed:
        QMessageBox::critical(nullptr, QStringLiteral("Студентско приложение"),
                              QStringLiteral("Студентското приложение не тръгна.\n\n%1").arg(error));
        return 1;
    }

    StudentsWindow window(server.address(), server.isTrialLogin());
    window.show();
    QTimer::singleShot(0, &window, &StudentsWindow::openInBrowser); // щом прозорецът се покаже
    return app.exec();
}
