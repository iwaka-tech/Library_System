#pragma once

#include "eresourcerepository.h"

#include <QWidget>

class QLabel;
class QListWidget;
class QPushButton;
class QTextBrowser;

// Табът "Бази данни": електронни ресурси с описание и връзка към сайта.
// Библиотекарят може да ги променя, читателят - само да ги разглежда.
class EResourcesTab : public QWidget
{
    Q_OBJECT

public:
    explicit EResourcesTab(bool canEdit, QWidget *parent = nullptr);

public slots:
    void refresh();

private slots:
    void showSelected();
    void openSelected();
    void addResource();
    void editSelected();
    void deleteSelected();

private:
    EResource selected() const; // id = 0, ако няма избран

    EResourceRepository m_repository;
    QList<EResource> m_resources;
    QListWidget *m_list = nullptr;
    QLabel *m_title = nullptr;
    QLabel *m_url = nullptr;
    QTextBrowser *m_description = nullptr;
    QPushButton *m_openButton = nullptr;
    QPushButton *m_editButton = nullptr;
    QPushButton *m_deleteButton = nullptr;
};
