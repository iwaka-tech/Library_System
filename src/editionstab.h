#pragma once

#include "editionrepository.h"

#include <QWidget>

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;

// Табът "Материали" на дигиталната библиотека: електронните издания.
// readOnly = каталог за студенти (търсене, отваряне, запазване на копие).
class EditionsTab : public QWidget
{
    Q_OBJECT

public:
    explicit EditionsTab(bool readOnly, QWidget *parent = nullptr);

    // Качва файлове (и от "плъзни и пусни") - всеки минава през EditionDialog.
    void uploadFiles(const QStringList &paths);

public slots:
    void refresh();
    void reloadFilters();

signals:
    // За бутоните, които се добавят отвън (импорт от CSV, сканиране).
    void editionsChanged();

protected:
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private slots:
    void chooseFiles();
    void editSelected();
    void deleteSelected();
    void openSelected();
    void saveCopyOfSelected();
    void manageCategories();
    void importCsv();
    void scanBook();
    void updateButtons();

private:
    int selectedId() const;
    // Копира файла с оригиналното име във временна папка - отваря се
    // копието, за да не може програма за четене да промени хранилището.
    QString exportToTemp(const Edition &edition, QString *errorMessage) const;

    EditionRepository m_repository;
    bool m_readOnly = false;
    QLineEdit *m_search = nullptr;
    QComboBox *m_category = nullptr;
    QComboBox *m_format = nullptr;
    QTableWidget *m_table = nullptr;
    QLabel *m_count = nullptr;
    QPushButton *m_open = nullptr;
    QPushButton *m_saveCopy = nullptr;
    QPushButton *m_edit = nullptr;
    QPushButton *m_delete = nullptr;
    class QHBoxLayout *m_buttonRow = nullptr;
};
