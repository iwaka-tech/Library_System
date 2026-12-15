#pragma once

#include "categoryrepository.h"

#include <QDialog>

class QPushButton;
class QTableWidget;

// Прозорец "Категории" (ФИ-2): добавяне, преименуване и изтриване.
// Отваря се от таба "Материали".
class CategoriesDialog : public QDialog
{
    Q_OBJECT

public:
    explicit CategoriesDialog(QWidget *parent = nullptr);

private slots:
    void addCategory();
    void renameSelected();
    void removeSelected();
    void updateButtons();

private:
    void refresh(int selectId = 0); // selectId - коя категория да остане избрана
    Category selectedCategory() const; // id = 0, ако няма избран ред

    CategoryRepository m_repository;
    QTableWidget *m_table = nullptr;
    QPushButton *m_renameButton = nullptr;
    QPushButton *m_removeButton = nullptr;
};
