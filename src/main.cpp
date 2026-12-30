#include "backup.h"
#include "backupdialog.h"
#include "bulgarian.h"
#include "database.h"
#include "datafolder.h"
#include "filestore.h"
#include "mainwindow.h"
#include "singlerun.h"

#include <QApplication>
#include <QMessageBox>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);

    // Името определя папката за данни (вж. DataFolder).
    QApplication::setApplicationName(QStringLiteral("LibrarySystem"));
    useBulgarianQt();

    const SingleRun run(DataFolder::file(QStringLiteral("librarians.lock")));
    if (!run.isFirst()) {
        if (!run.showRunning())
            QMessageBox::information(nullptr, QStringLiteral("Библиотека"),
                                     QStringLiteral("Програмата вече е пусната на този компютър."));
        return 0;
    }

    // Архивът е ПРЕДИ отварянето: Database::open може да обнови таблиците до
    // нова версия и искаме копие и отпреди това.
    const QString databasePath = Database::defaultFilePath();
    const Backup backup(Backup::defaultFolder(), FileStore::defaultRoot());
    QString backupError, error;
    const bool saved = backup.createAutomatic(databasePath, &backupError);
    // Неуспешен архив: пълен диск ли е или самата база е повредена?
    const bool healthy = saved || Backup::isHealthy(databasePath, &error);

    bool opened = healthy && Database::open(databasePath, &error);
    if (!opened)
        opened = BackupUi::offerRecovery(backup, databasePath, error);
    // Леко повредена база понякога още се отваря - ако библиотекарят е отказал
    // възстановяването (или няма архив), поне да може да си види данните.
    if (!opened && !healthy)
        opened = Database::open(databasePath, &error);
    // Без база данни програмата няма смисъл - излизаме, вместо да
    // продължим с "наполовина" работеща система.
    if (!opened)
        return 1;
    if (!saved && healthy) {
        QMessageBox::warning(nullptr, QStringLiteral("Архив"),
                             QStringLiteral("Автоматичният архив не беше направен.\n\n%1").arg(backupError));
    }

    // Това е програмата на библиотекаря - засега без вход (решение от
    // 16.12.2026). Входът с Google (logindialog, googlesignin,
    // accessrepository) е запазен за студентското приложение.
    int result = 0;
    {
        MainWindow window;
        window.show();
        result = app.exec(); // цикълът на събитията: работи до затваряне на прозореца
    } // тук прозорецът (и таблиците в него) се унищожава - ПРЕДИ да затворим базата

    Database::close();
    return result;
}
