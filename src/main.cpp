#include "database.h"
#include "logindialog.h"
#include "mainwindow.h"
#include "profiledialog.h"
#include "studentrepository.h"

#include <QApplication>
#include <QEventLoop>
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

    // Програмата не приключва, когато се затвори прозорецът за вход
    // (той също е "последен прозорец") - краят решаваме ние по-долу.
    QApplication::setQuitOnLastWindowClosed(false);

    // Цикъл: вход -> главен прозорец -> при "Изход от акаунта" пак вход.
    while (true) {
        LoginDialog login;
        if (login.exec() != QDialog::Accepted)
            break;

        // Студент: записваме входа и, ако профилът не е попълнен (или
        // библиотекарят е добавил ново задължително поле), искаме да го попълни.
        const UserSession session = login.session();
        if (!session.isLibrarian() && !session.email.isEmpty()) {
            StudentRepository students;
            students.recordLogin(session.email, session.name, nullptr);
            if (!students.isProfileComplete(session.email)) {
                const auto me = students.student(session.email);
                ProfileDialog profile(students.fields(), me ? me->values : QHash<int, QString>(), false);
                if (profile.exec() != QDialog::Accepted)
                    continue; // без профил - обратно към входа
                QString saveError;
                if (!students.saveProfile(session.email, profile.values(), &saveError)) {
                    QMessageBox::warning(nullptr, profile.windowTitle(), saveError);
                    continue;
                }
            }
        }

        bool logout = false;
        {
            MainWindow window(session, login.domain());
            QEventLoop loop;
            QObject::connect(&window, &MainWindow::closed, &loop, [&](bool wantsLogout) {
                logout = wantsLogout;
                loop.quit();
            });
            window.show();
            loop.exec(); // цикълът на събитията: работи до затваряне на прозореца
        } // тук прозорецът (и таблиците в него) се унищожава - ПРЕДИ да затворим базата
        if (!logout)
            break;
    }

    Database::close();
    return 0;
}
