#pragma once

#include "materialrepository.h"

#include <QWidget>

class QComboBox;
class QLineEdit;
class QPushButton;
class QTableWidget;

// Табът "Материали": търсене, списък и бутони за добавяне/редакция/изтриване.
class MaterialsTab : public QWidget
{
    Q_OBJECT

public:
    // readOnly = каталог за читатели: само търсене, без бутони за промяна.
    explicit MaterialsTab(bool readOnly = false, QWidget *parent = nullptr);

public slots:
    // Презарежда списъка от базата според текущите критерии за търсене.
    void refresh();

private slots:
    void addMaterial();
    void editSelected();
    void deleteSelected();
    void changeStatusOfSelected();
    void manageCategories();
    void updateButtons();

private:
    void reloadCategoryFilter();
    int selectedMaterialId() const; // 0, ако няма избран ред

    MaterialRepository m_repository;

    QLineEdit *m_searchEdit = nullptr;
    QComboBox *m_categoryFilter = nullptr;
    QComboBox *m_statusFilter = nullptr;
    QTableWidget *m_table = nullptr;
    QPushButton *m_editButton = nullptr;
    QPushButton *m_deleteButton = nullptr;
    QPushButton *m_statusButton = nullptr;
};
