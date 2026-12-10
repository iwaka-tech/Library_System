#pragma once

#include "report.h"
#include "reportservice.h"

#include <QWidget>

class QComboBox;
class QLabel;
class QPrinter;
class QPushButton;
class QTableWidget;

// Табът "Справки" (ФИ-7…ФИ-10, ФИ-16).
//
// Библиотекарят избира справка и критерий; резултатът се показва веднага.
// Всяка справка може да се запише в CSV, да се отпечата или да се запази
// като PDF. Табът не знае как е изготвена справката - получава готов
// Report от ReportService и само го показва/експортира.
class ReportsTab : public QWidget
{
    Q_OBJECT

public:
    explicit ReportsTab(QWidget *parent = nullptr);

public slots:
    // Презарежда категориите, авторите и текущата справка
    // (извиква се при отваряне на таба - данните може да са се променили).
    void refresh();

private slots:
    void generate();
    void exportCsv();
    void print();
    void savePdf();

private:
    enum class ReportType { ByCategory, ByAuthor, ReadersWithLoans, Overdue };

    void reloadCategories();
    void reloadAuthors();
    void updateParameterWidgets();
    void showReport();
    void showStatus(const QString &text, bool error);
    void printReport(QPrinter *printer) const;
    QString askSavePath(const QString &title, const QString &extension, const QString &filter);

    ReportService m_service;
    Report m_report;
    QString m_lastDirectory; // последната папка за запис - предлага се следващия път

    QComboBox *m_reportType = nullptr;
    QLabel *m_categoryLabel = nullptr;
    QComboBox *m_categoryCombo = nullptr;
    QLabel *m_authorLabel = nullptr;
    QComboBox *m_authorCombo = nullptr;

    QLabel *m_titleLabel = nullptr;
    QLabel *m_infoLabel = nullptr;
    QTableWidget *m_table = nullptr;
    QLabel *m_summaryLabel = nullptr;
    QLabel *m_statusLabel = nullptr;

    QPushButton *m_csvButton = nullptr;
    QPushButton *m_printButton = nullptr;
    QPushButton *m_pdfButton = nullptr;
};
