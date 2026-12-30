#pragma once

#include <QMainWindow>

class EditionsTab;
class InquiriesTab;
class LoansTab;
class MaterialsTab;
class ReadersTab;
class ReportsTab;
class StatisticsTab;
class StudentsTab;
class QTabWidget;

// Главният прозорец на библиотекаря: по един таб за всяка част от системата.
// (Студентите ще ползват отделно приложение - там отиват каталогът за
// четене, базите данни и профилът.)
class MainWindow : public QMainWindow
{
    Q_OBJECT // нужно за всеки клас със сигнали/слотове (обработва се от moc)

public:
    explicit MainWindow(QWidget *parent = nullptr);

private slots:
    void onTabChanged(int index);
    void showBackups();

private:
    // Показва ли се физическият фонд (settings.ini, по подразбиране не).
    static bool loansFeatureEnabled();

    QTabWidget *m_tabs = nullptr;
    EditionsTab *m_editionsTab = nullptr;
    StudentsTab *m_studentsTab = nullptr;
    InquiriesTab *m_inquiriesTab = nullptr;
    StatisticsTab *m_statisticsTab = nullptr;
    MaterialsTab *m_materialsTab = nullptr;
    ReadersTab *m_readersTab = nullptr;
    LoansTab *m_loansTab = nullptr;
    ReportsTab *m_reportsTab = nullptr;
};
