#pragma once

#include "accessrepository.h"

#include <QMainWindow>

class EditionsTab;
class EResourcesTab;
class LoansTab;
class MaterialsTab;
class MyLoansTab;
class ReadersTab;
class ReportsTab;
class StudentsTab;
class QTabWidget;

// Главният прозорец: по един таб за всяка част от системата.
// Библиотекарят вижда всички табове, читателят - само каталога,
// своите заемания и базите данни.
class MainWindow : public QMainWindow
{
    Q_OBJECT // нужно за всеки клас със сигнали/слотове (обработва се от moc)

public:
    MainWindow(const UserSession &session, const QString &domain, QWidget *parent = nullptr);

signals:
    // Прозорецът е затворен; logout = потребителят е избрал "Изход от акаунта".
    void closed(bool logout);

protected:
    void closeEvent(QCloseEvent *event) override;

private slots:
    void onTabChanged(int index);

private:
    void createMenu();
    // Показват ли се заеманията и справките (settings.ini, по подразбиране не).
    static bool loansFeatureEnabled();

    UserSession m_session;
    QString m_domain;
    bool m_logout = false;
    QTabWidget *m_tabs = nullptr;
    EditionsTab *m_editionsTab = nullptr;
    StudentsTab *m_studentsTab = nullptr;
    MaterialsTab *m_materialsTab = nullptr;
    ReadersTab *m_readersTab = nullptr;
    LoansTab *m_loansTab = nullptr;
    ReportsTab *m_reportsTab = nullptr;
    MyLoansTab *m_myLoansTab = nullptr;
    EResourcesTab *m_resourcesTab = nullptr;
};
