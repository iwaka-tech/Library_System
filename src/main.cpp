#include "database.h"
#include "mainwindow.h"

#include <QApplication>
#include <QMessageBox>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);

    // Името определя папката за данни (вж. Database::defaultFilePath).
    QApplication::setApplicationName(QStringLiteral("LibrarySystem"));

    // Без база данни програмата няма смисъл - при грешка показваме
    // съобщение и излизаме, вместо да продължим с "наполовина" работеща система.
    QString error;
    if (!Database::open(Database::defaultFilePath(), &error)) {
        QMessageBox::critical(nullptr, QStringLiteral("Грешка при отваряне на базата"), error);
        return 1;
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
