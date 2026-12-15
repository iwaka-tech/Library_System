#pragma once

#include "studentrepository.h"

#include <QDialog>
#include <QWidget>

class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;

// Табът "Студенти" (библиотекар): кои студенти са влизали и какво са
// попълнили, + настройка на полетата на профила.
class StudentsTab : public QWidget
{
    Q_OBJECT

public:
    explicit StudentsTab(QWidget *parent = nullptr);

public slots:
    void refresh();

private:
    void editFields();
    void removeSelected();

    StudentRepository m_repository;
    QLineEdit *m_search = nullptr;
    QTableWidget *m_table = nullptr;
    QLabel *m_summary = nullptr;
    QPushButton *m_remove = nullptr;
};

// Настройка на полетата: добавяне, редакция, изтриване, подреждане.
class StudentFieldsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit StudentFieldsDialog(QWidget *parent = nullptr);

private:
    void refresh(int selectId = 0);
    void addField();
    void editField();
    void removeField();
    void move(int delta);
    void preview();
    int selectedId() const;

    StudentRepository m_repository;
    QList<StudentField> m_fields;
    QTableWidget *m_table = nullptr;
};
