#pragma once

#include "readerrepository.h"

#include <QWidget>

class QCheckBox;
class QLineEdit;
class QPushButton;
class QTableWidget;

// Табът "Читатели": търсене, списък, регистрация, редакция,
// изтриване и анонимизиране.
class ReadersTab : public QWidget
{
    Q_OBJECT

public:
    explicit ReadersTab(QWidget *parent = nullptr);

public slots:
    void refresh();

private slots:
    void addReader();
    void editSelected();
    void deleteSelected();
    void anonymizeSelected();
    void updateButtons();

private:
    int selectedReaderId() const; // 0, ако няма избран ред

    ReaderRepository m_repository;

    QLineEdit *m_searchEdit = nullptr;
    QCheckBox *m_showAnonymized = nullptr;
    QTableWidget *m_table = nullptr;
    QPushButton *m_editButton = nullptr;
    QPushButton *m_deleteButton = nullptr;
    QPushButton *m_anonymizeButton = nullptr;
};
