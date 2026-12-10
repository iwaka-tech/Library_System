#pragma once

#include <QMainWindow>

class LoansTab;
class MaterialsTab;
class ReadersTab;
class ReportsTab;
class QTabWidget;

// Главният прозорец: по един таб за всяка част от системата.
class MainWindow : public QMainWindow
{
    Q_OBJECT // нужно за всеки клас със сигнали/слотове (обработва се от moc)

public:
    explicit MainWindow(QWidget *parent = nullptr);

private slots:
    void onTabChanged(int index);

private:
    QTabWidget *m_tabs = nullptr;
    MaterialsTab *m_materialsTab = nullptr;
    ReadersTab *m_readersTab = nullptr;
    LoansTab *m_loansTab = nullptr;
    ReportsTab *m_reportsTab = nullptr;
};
