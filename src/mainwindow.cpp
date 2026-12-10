#include "mainwindow.h"

#include "loanstab.h"
#include "materialstab.h"
#include "readerstab.h"
#include "reportstab.h"

#include <QDir>
#include <QSqlDatabase>
#include <QStatusBar>
#include <QTabWidget>

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("Библиотечна информационна система"));
    resize(1000, 650);

    // Родителят (this) поема собствеността: Qt ще изтрие табовете
    // автоматично, когато се затвори прозорецът - затова няма delete.
    m_tabs = new QTabWidget(this);
    m_materialsTab = new MaterialsTab;
    m_tabs->addTab(m_materialsTab, QStringLiteral("Материали"));
    m_readersTab = new ReadersTab;
    m_tabs->addTab(m_readersTab, QStringLiteral("Читатели"));
    m_loansTab = new LoansTab;
    m_tabs->addTab(m_loansTab, QStringLiteral("Заемания"));
    m_reportsTab = new ReportsTab;
    m_tabs->addTab(m_reportsTab, QStringLiteral("Справки"));
    setCentralWidget(m_tabs);

    // Заемане в друг таб променя статуса на материалите - затова при
    // отваряне на таб презареждаме данните му.
    connect(m_tabs, &QTabWidget::currentChanged, this, &MainWindow::onTabChanged);

    // Показваме къде е файлът на базата - полезно при архивиране и проверка.
    const QString dbPath = QSqlDatabase::database().databaseName();
    statusBar()->showMessage(QStringLiteral("База данни: %1").arg(QDir::toNativeSeparators(dbPath)));
}

void MainWindow::onTabChanged(int index)
{
    QWidget *tab = m_tabs->widget(index);
    if (tab == m_materialsTab)
        m_materialsTab->refresh();
    else if (tab == m_readersTab)
        m_readersTab->refresh();
    else if (tab == m_loansTab)
        m_loansTab->refresh();
    else if (tab == m_reportsTab)
        m_reportsTab->refresh();
}
