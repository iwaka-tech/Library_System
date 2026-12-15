#pragma once

#include "accessrepository.h"

#include <QDialog>

class QListWidget;
class QPushButton;

// Кои университетски имейли имат права на библиотекар.
class LibrariansDialog : public QDialog
{
    Q_OBJECT

public:
    LibrariansDialog(const QString &currentEmail, const QString &domain, QWidget *parent = nullptr);

private:
    void refresh();
    void addLibrarian();
    void removeSelected();

    AccessRepository m_repository;
    QString m_currentEmail;
    QString m_domain;
    QListWidget *m_list = nullptr;
    QPushButton *m_removeButton = nullptr;
};
