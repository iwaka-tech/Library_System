#include "mainwindow.h"

#include "editionstab.h"
#include "eresourcestab.h"
#include "librariansdialog.h"
#include "loanstab.h"
#include "materialstab.h"
#include "myloanstab.h"
#include "readerstab.h"
#include "reportstab.h"
#include "studentstab.h"
#include "profiledialog.h"

#include <QCloseEvent>
#include <QDir>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QSettings>
#include <QStandardPaths>
#include <QSqlDatabase>
#include <QStatusBar>
#include <QTabWidget>

MainWindow::MainWindow(const UserSession &session, const QString &domain, QWidget *parent)
    : QMainWindow(parent)
    , m_session(session)
    , m_domain(domain)
{
    setWindowTitle(QStringLiteral("Библиотечна информационна система"));
    resize(1000, 650);

    // Родителят (m_tabs) поема собствеността: Qt ще изтрие табовете
    // автоматично, когато се затвори прозорецът - затова няма delete.
    m_tabs = new QTabWidget(this);

    // Системата е дигитална библиотека, затова заеманията и справките
    // (за физически екземпляри) по подразбиране са скрити. Кодът, базата и
    // тестовете им остават - включват се от settings.ini (вж. README):
    //   [features]
    //   loans=true
    const bool loansEnabled = loansFeatureEnabled();

    // Материали = електронните издания. Физическият фонд (materials,
    // читатели, заемания, справки) се показва само с включени заемания.
    m_editionsTab = new EditionsTab(/*readOnly=*/!m_session.isLibrarian());
    m_tabs->addTab(m_editionsTab, m_session.isLibrarian() ? QStringLiteral("Материали") : QStringLiteral("Каталог"));

    if (m_session.isLibrarian()) {
        m_studentsTab = new StudentsTab;
        m_tabs->addTab(m_studentsTab, QStringLiteral("Студенти"));
        if (loansEnabled) {
            m_materialsTab = new MaterialsTab;
            m_tabs->addTab(m_materialsTab, QStringLiteral("Физически фонд"));
            m_readersTab = new ReadersTab;
            m_tabs->addTab(m_readersTab, QStringLiteral("Читатели"));
            m_loansTab = new LoansTab;
            m_tabs->addTab(m_loansTab, QStringLiteral("Заемания"));
            m_reportsTab = new ReportsTab;
            m_tabs->addTab(m_reportsTab, QStringLiteral("Справки"));
        }
    } else if (loansEnabled) {
        m_materialsTab = new MaterialsTab(/*readOnly=*/true);
        m_tabs->addTab(m_materialsTab, QStringLiteral("Физически фонд"));
        m_myLoansTab = new MyLoansTab(m_session.readerId);
        m_tabs->addTab(m_myLoansTab, QStringLiteral("Моите заемания"));
    }
    m_resourcesTab = new EResourcesTab(/*canEdit=*/m_session.isLibrarian());
    m_tabs->addTab(m_resourcesTab, QStringLiteral("Бази данни"));
    setCentralWidget(m_tabs);

    // Заемане в друг таб променя статуса на материалите - затова при
    // отваряне на таб презареждаме данните му.
    connect(m_tabs, &QTabWidget::currentChanged, this, &MainWindow::onTabChanged);

    createMenu();

    // Кой е влязъл и къде е файлът на базата - полезно при архивиране и проверка.
    const QString who = m_session.email.isEmpty()
                            ? QStringLiteral("Локален режим (без вход)")
                            : QStringLiteral("%1 (%2)").arg(m_session.email,
                                  m_session.isLibrarian() ? QStringLiteral("библиотекар") : QStringLiteral("читател"));
    const QString dbPath = QSqlDatabase::database().databaseName();
    statusBar()->showMessage(m_session.isLibrarian()
                                 ? QStringLiteral("%1   |   База данни: %2").arg(who, QDir::toNativeSeparators(dbPath))
                                 : who);
}

bool MainWindow::loansFeatureEnabled()
{
    // %APPDATA%/LibrarySystem/settings.ini - до базата данни.
    const QString path = QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
                             .filePath(QStringLiteral("settings.ini"));
    return QSettings(path, QSettings::IniFormat).value(QStringLiteral("features/loans"), false).toBool();
}

void MainWindow::createMenu()
{
    QMenu *account = menuBar()->addMenu(QStringLiteral("Акаунт"));
    QAction *who = account->addAction(m_session.email.isEmpty() ? QStringLiteral("Локален режим") : m_session.email);
    who->setEnabled(false);
    account->addSeparator();
    if (m_session.isLibrarian() && !m_session.email.isEmpty()) {
        connect(account->addAction(QStringLiteral("Библиотекари…")), &QAction::triggered, this, [this] {
            LibrariansDialog(m_session.email, m_domain, this).exec();
        });
    }
    if (!m_session.isLibrarian()) {
        connect(account->addAction(QStringLiteral("Моят профил…")), &QAction::triggered, this, [this] {
            StudentRepository repo;
            const auto me = repo.student(m_session.email);
            ProfileDialog dialog(repo.fields(), me ? me->values : QHash<int, QString>(), false, this);
            if (dialog.exec() != QDialog::Accepted)
                return;
            QString error;
            if (!repo.saveProfile(m_session.email, dialog.values(), &error))
                QMessageBox::warning(this, dialog.windowTitle(), error);
        });
    }
    connect(account->addAction(QStringLiteral("Изход от акаунта")), &QAction::triggered, this, [this] {
        m_logout = true;
        close();
    });
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    QMainWindow::closeEvent(event);
    emit closed(m_logout);
}

void MainWindow::onTabChanged(int index)
{
    QWidget *tab = m_tabs->widget(index);
    // Табове, които не са създадени (за читател), са nullptr и не съвпадат.
    if (tab == m_studentsTab)
        m_studentsTab->refresh();
    else if (tab == m_editionsTab)
        m_editionsTab->reloadFilters(); // категориите може да са сменени в друг таб
    else if (tab == m_myLoansTab)
        m_myLoansTab->refresh();
    else if (tab == m_resourcesTab)
        m_resourcesTab->refresh();
    else if (tab == m_materialsTab)
        m_materialsTab->refresh();
    else if (tab == m_readersTab)
        m_readersTab->refresh();
    else if (tab == m_loansTab)
        m_loansTab->refresh();
    else if (tab == m_reportsTab)
        m_reportsTab->refresh();
}
