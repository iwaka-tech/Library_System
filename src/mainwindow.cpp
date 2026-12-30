#include "mainwindow.h"

#include "backupdialog.h"
#include "datafolder.h"
#include "editionstab.h"
#include "filestore.h"
#include "inquiriestab.h"
#include "loanstab.h"
#include "materialstab.h"
#include "readerstab.h"
#include "reportstab.h"
#include "statisticstab.h"
#include "studentstab.h"

#include "tutorialdialog.h"
#include <QDir>
#include <QMenu>
#include <QMenuBar>
#include <QSettings>
#include <QSqlDatabase>
#include <QStatusBar>
#include <QTabWidget>

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("Библиотечна информационна система"));
    resize(1100, 680);

    // Родителят (m_tabs) поема собствеността: Qt ще изтрие табовете
    // автоматично, когато се затвори прозорецът - затова няма delete.
    m_tabs = new QTabWidget(this);

    m_editionsTab = new EditionsTab(/*readOnly=*/false);
    m_tabs->addTab(m_editionsTab, QStringLiteral("Материали"));
    m_studentsTab = new StudentsTab;
    m_tabs->addTab(m_studentsTab, QStringLiteral("Студенти"));
    m_inquiriesTab = new InquiriesTab;
    m_tabs->addTab(m_inquiriesTab, QStringLiteral("Запитвания"));
    // Броят в името на таба личи и докато се работи в друг таб.
    connect(m_inquiriesTab, &InquiriesTab::waitingChanged, this, [this](int count) {
        m_tabs->setTabText(m_tabs->indexOf(m_inquiriesTab),
                           count > 0 ? QStringLiteral("Запитвания (%1)").arg(count) : QStringLiteral("Запитвания"));
    });
    m_inquiriesTab->refresh();
    m_statisticsTab = new StatisticsTab;
    m_tabs->addTab(m_statisticsTab, QStringLiteral("Статистика"));

    // Системата засега е дигитална библиотека, затова физическият фонд,
    // читателите, заеманията и справките са скрити. Кодът, базата и
    // тестовете им остават - включват се от settings.ini (вж. README):
    //   [features]
    //   loans=true
    if (loansFeatureEnabled()) {
        m_materialsTab = new MaterialsTab;
        m_tabs->addTab(m_materialsTab, QStringLiteral("Физически фонд"));
        m_readersTab = new ReadersTab;
        m_tabs->addTab(m_readersTab, QStringLiteral("Читатели"));
        m_loansTab = new LoansTab;
        m_tabs->addTab(m_loansTab, QStringLiteral("Заемания"));
        m_reportsTab = new ReportsTab;
        m_tabs->addTab(m_reportsTab, QStringLiteral("Справки"));
    }
    setCentralWidget(m_tabs);

    // Промяна в един таб (напр. нова категория) засяга други - затова при
    // отваряне на таб презареждаме данните му.
    connect(m_tabs, &QTabWidget::currentChanged, this, &MainWindow::onTabChanged);

    QMenu *data = menuBar()->addMenu(QStringLiteral("Данни"));
    connect(data->addAction(QStringLiteral("Архив и възстановяване…")), &QAction::triggered, this,
            &MainWindow::showBackups);

    // Меню "Помощ": всички видео уроци на едно място.
    QMenu *help = menuBar()->addMenu(QStringLiteral("Помощ"));
    connect(help->addAction(QStringLiteral("Видео уроци…")), &QAction::triggered, this,
            [this] { TutorialListDialog(this).exec(); });

    // Къде е файлът на базата - полезно при архивиране и проверка.
    statusBar()->showMessage(QStringLiteral("База данни: %1")
                                 .arg(QDir::toNativeSeparators(QSqlDatabase::database().databaseName())));
}

void MainWindow::showBackups()
{
    BackupDialog dialog(Backup(Backup::defaultFolder(), FileStore::defaultRoot()), this);
    // Другите табове се презареждат сами, когато бъдат отворени.
    connect(&dialog, &BackupDialog::restored, this, [this] { onTabChanged(m_tabs->currentIndex()); });
    dialog.exec();
}

bool MainWindow::loansFeatureEnabled()
{
    return QSettings(DataFolder::settingsFile(), QSettings::IniFormat).value(QStringLiteral("features/loans"), false).toBool();
}

void MainWindow::onTabChanged(int index)
{
    QWidget *tab = m_tabs->widget(index);
    // Скритите табове са nullptr и не съвпадат.
    if (tab == m_editionsTab)
        m_editionsTab->reloadFilters(); // категориите може да са сменени в друг таб
    else if (tab == m_studentsTab)
        m_studentsTab->refresh();
    else if (tab == m_inquiriesTab)
        m_inquiriesTab->refresh();
    else if (tab == m_statisticsTab)
        m_statisticsTab->refresh();
    else if (tab == m_materialsTab)
        m_materialsTab->refresh();
    else if (tab == m_readersTab)
        m_readersTab->refresh();
    else if (tab == m_loansTab)
        m_loansTab->refresh();
    else if (tab == m_reportsTab)
        m_reportsTab->refresh();
}
