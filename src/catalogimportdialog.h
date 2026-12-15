#pragma once

#include "catalogimport.h"

#include <QDialog>

class EditionRepository;
class QLabel;
class QPushButton;
class QTableWidget;

// Внасяне на каталог от CSV: избор на файл -> преглед ред по ред -> внасяне.
class CatalogImportDialog : public QDialog
{
    Q_OBJECT

public:
    explicit CatalogImportDialog(const EditionRepository &repository, QWidget *parent = nullptr);
    int importedCount() const { return m_imported; }

private:
    void chooseCsv();
    void saveTemplate();
    void runImport();
    void showRows();

    const EditionRepository &m_repository;
    QList<ImportRow> m_rows;
    int m_imported = 0;
    QLabel *m_summary = nullptr;
    QTableWidget *m_table = nullptr;
    QPushButton *m_importButton = nullptr;
};
