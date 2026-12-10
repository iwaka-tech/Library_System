#include "reportstab.h"

#include "categoryrepository.h"
#include "reportexport.h"

#include <QComboBox>
#include <QCompleter>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPageLayout>
#include <QPageSize>
#include <QPrintDialog>
#include <QPrinter>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QTableWidget>
#include <QTextDocument>
#include <QVBoxLayout>

ReportsTab::ReportsTab(QWidget *parent)
    : QWidget(parent)
    , m_lastDirectory(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation))
{
    // ----- Избор на справка и критерий -----
    m_reportType = new QComboBox;
    m_reportType->addItem(QStringLiteral("Материали по категория"), int(ReportType::ByCategory));
    m_reportType->addItem(QStringLiteral("Материали от автор"), int(ReportType::ByAuthor));
    m_reportType->addItem(QStringLiteral("Читатели с текущо заети материали"), int(ReportType::ReadersWithLoans));
    m_reportType->addItem(QStringLiteral("Просрочени заемания"), int(ReportType::Overdue));

    m_categoryLabel = new QLabel(QStringLiteral("Категория:"));
    m_categoryCombo = new QComboBox;

    // Автор: може да се избере от списъка или да се напише част от името.
    m_authorLabel = new QLabel(QStringLiteral("Автор:"));
    m_authorCombo = new QComboBox;
    m_authorCombo->setEditable(true);
    m_authorCombo->setInsertPolicy(QComboBox::NoInsert); // написаното не се добавя в списъка
    m_authorCombo->setMinimumWidth(220);
    m_authorCombo->lineEdit()->setPlaceholderText(QStringLiteral("всички автори"));
    m_authorCombo->completer()->setFilterMode(Qt::MatchContains);
    m_authorCombo->completer()->setCompletionMode(QCompleter::PopupCompletion);

    auto *refreshButton = new QPushButton(QStringLiteral("Опресни"));
    refreshButton->setToolTip(QStringLiteral("Изготвя справката отново с текущите данни"));

    auto *criteriaRow = new QHBoxLayout;
    criteriaRow->addWidget(new QLabel(QStringLiteral("Справка:")));
    criteriaRow->addWidget(m_reportType);
    criteriaRow->addSpacing(12);
    criteriaRow->addWidget(m_categoryLabel);
    criteriaRow->addWidget(m_categoryCombo);
    criteriaRow->addWidget(m_authorLabel);
    criteriaRow->addWidget(m_authorCombo);
    criteriaRow->addStretch();
    criteriaRow->addWidget(refreshButton);

    // ----- Заглавие на справката -----
    m_titleLabel = new QLabel;
    QFont titleFont = m_titleLabel->font();
    titleFont.setPointSizeF(titleFont.pointSizeF() * 1.4);
    titleFont.setBold(true);
    m_titleLabel->setFont(titleFont);
    m_infoLabel = new QLabel;

    // ----- Таблицата -----
    m_table = new QTableWidget;
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->verticalHeader()->hide();
    // Без подреждане с клик: справката е документ и редът ѝ на екрана
    // трябва да е същият като в CSV и на хартия.
    m_table->setSortingEnabled(false);

    m_summaryLabel = new QLabel;
    QFont summaryFont = m_summaryLabel->font();
    summaryFont.setBold(true);
    m_summaryLabel->setFont(summaryFont);

    // ----- Експорт -----
    m_csvButton = new QPushButton(QStringLiteral("Експорт в CSV…"));
    m_csvButton->setToolTip(QStringLiteral("Файл за Excel или друга програма за таблици"));
    m_printButton = new QPushButton(QStringLiteral("Печат…"));
    m_pdfButton = new QPushButton(QStringLiteral("Запази като PDF…"));

    m_statusLabel = new QLabel;
    m_statusLabel->setWordWrap(true);
    m_statusLabel->setTextInteractionFlags(Qt::TextSelectableByMouse); // пътят може да се копира

    auto *buttonRow = new QHBoxLayout;
    buttonRow->addWidget(m_summaryLabel);
    buttonRow->addStretch();
    buttonRow->addWidget(m_csvButton);
    buttonRow->addWidget(m_printButton);
    buttonRow->addWidget(m_pdfButton);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(criteriaRow);
    layout->addWidget(m_titleLabel);
    layout->addWidget(m_infoLabel);
    layout->addWidget(m_table, 1);
    layout->addLayout(buttonRow);
    layout->addWidget(m_statusLabel);

    // ----- Връзки: всяка промяна на критериите изготвя справката наново -----
    connect(m_reportType, &QComboBox::currentIndexChanged, this, [this] {
        updateParameterWidgets();
        generate();
    });
    connect(m_categoryCombo, &QComboBox::currentIndexChanged, this, &ReportsTab::generate);
    connect(m_authorCombo, &QComboBox::editTextChanged, this, &ReportsTab::generate);
    connect(refreshButton, &QPushButton::clicked, this, &ReportsTab::refresh);
    connect(m_csvButton, &QPushButton::clicked, this, &ReportsTab::exportCsv);
    connect(m_printButton, &QPushButton::clicked, this, &ReportsTab::print);
    connect(m_pdfButton, &QPushButton::clicked, this, &ReportsTab::savePdf);

    updateParameterWidgets();
    refresh();
}

// ---------------------------------------------------------------------

void ReportsTab::refresh()
{
    reloadCategories();
    reloadAuthors();
    generate();
}

void ReportsTab::reloadCategories()
{
    // QSignalBlocker: докато пълним списъка, не искаме currentIndexChanged
    // да изготвя справката при всеки добавен ред.
    const QSignalBlocker blocker(m_categoryCombo);
    const int selectedId = m_categoryCombo->currentData().toInt();

    m_categoryCombo->clear();
    m_categoryCombo->addItem(QStringLiteral("Всички категории"), 0);
    for (const Category &category : CategoryRepository().all())
        m_categoryCombo->addItem(category.name, category.id);

    // Запазваме избора, ако категорията още съществува.
    const int index = m_categoryCombo->findData(selectedId);
    m_categoryCombo->setCurrentIndex(index >= 0 ? index : 0);
}

void ReportsTab::reloadAuthors()
{
    const QSignalBlocker blocker(m_authorCombo);
    const QString text = m_authorCombo->currentText();
    m_authorCombo->clear();
    m_authorCombo->addItems(m_service.authors());
    m_authorCombo->setEditText(text); // написаното от потребителя остава
}

void ReportsTab::updateParameterWidgets()
{
    const auto type = ReportType(m_reportType->currentData().toInt());
    m_categoryLabel->setVisible(type == ReportType::ByCategory);
    m_categoryCombo->setVisible(type == ReportType::ByCategory);
    m_authorLabel->setVisible(type == ReportType::ByAuthor);
    m_authorCombo->setVisible(type == ReportType::ByAuthor);
}

void ReportsTab::generate()
{
    const QDate today = QDate::currentDate();
    QString error;

    switch (ReportType(m_reportType->currentData().toInt())) {
    case ReportType::ByCategory:
        m_report = m_service.materialsByCategory(m_categoryCombo->currentData().toInt(), today, &error);
        break;
    case ReportType::ByAuthor:
        m_report = m_service.materialsByAuthor(m_authorCombo->currentText(), today, &error);
        break;
    case ReportType::ReadersWithLoans:
        m_report = m_service.readersWithLoans(today, &error);
        break;
    case ReportType::Overdue:
        m_report = m_service.overdueLoans(today, &error);
        break;
    }

    showReport();
    if (error.isEmpty())
        m_statusLabel->clear();
    else
        showStatus(error, true);
}

void ReportsTab::showReport()
{
    m_titleLabel->setText(m_report.title);
    QString info = QStringLiteral("Към %1").arg(m_report.date.toString(QStringLiteral("dd.MM.yyyy")));
    if (!m_report.criteria.isEmpty())
        info.prepend(m_report.criteria + QStringLiteral(" · "));
    m_infoLabel->setText(info);

    m_table->clear();
    m_table->setColumnCount(int(m_report.headers.size()));
    m_table->setHorizontalHeaderLabels(m_report.headers);
    m_table->setRowCount(m_report.rowCount());

    const QColor red(0xB0, 0x30, 0x30);
    for (int row = 0; row < m_report.rowCount(); ++row) {
        const QStringList &cells = m_report.rows.at(row);
        for (int column = 0; column < cells.size(); ++column) {
            auto *item = new QTableWidgetItem(cells.at(column));
            if (m_report.numericColumns.contains(column))
                item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            if (column == m_report.alertColumn && cells.at(column).toInt() > 0) {
                item->setForeground(red);
                QFont bold = item->font();
                bold.setBold(true);
                item->setFont(bold);
            }
            m_table->setItem(row, column, item);
        }
    }
    m_table->resizeColumnsToContents();

    m_summaryLabel->setText(m_report.rows.isEmpty()
                                ? QStringLiteral("Няма данни по зададените критерии.")
                                : m_report.summary);

    // Празна справка няма какво да се експортира.
    const bool hasRows = !m_report.rows.isEmpty();
    m_csvButton->setEnabled(hasRows);
    m_printButton->setEnabled(hasRows);
    m_pdfButton->setEnabled(hasRows);
}

void ReportsTab::showStatus(const QString &text, bool error)
{
    m_statusLabel->setStyleSheet(error ? QStringLiteral("color: #B03030;") : QStringLiteral("color: #2E7D32;"));
    m_statusLabel->setText(text);
}

// ---------------------------------------------------------------------
// Експорт
// ---------------------------------------------------------------------

QString ReportsTab::askSavePath(const QString &title, const QString &extension, const QString &filter)
{
    const QString suggested = QDir(m_lastDirectory).filePath(ReportExport::suggestedFileName(m_report, extension));
    const QString path = QFileDialog::getSaveFileName(this, title, suggested, filter);
    if (!path.isEmpty())
        m_lastDirectory = QFileInfo(path).absolutePath();
    return path;
}

void ReportsTab::exportCsv()
{
    const QString path = askSavePath(QStringLiteral("Експорт в CSV"), QStringLiteral("csv"),
                                     QStringLiteral("CSV файл (*.csv)"));
    if (path.isEmpty())
        return; // потребителят е натиснал "Отказ"

    QString error;
    if (ReportExport::saveCsv(m_report, path, &error))
        showStatus(QStringLiteral("Записано: %1").arg(QDir::toNativeSeparators(path)), false);
    else
        showStatus(error, true);
}

void ReportsTab::printReport(QPrinter *printer) const
{
    // Широките справки (много колони) се печатат на хоризонтален лист.
    const auto orientation = m_report.headers.size() > 6 ? QPageLayout::Landscape : QPageLayout::Portrait;
    printer->setPageLayout(QPageLayout(QPageSize(QPageSize::A4), orientation,
                                       QMarginsF(15, 15, 15, 15), QPageLayout::Millimeter));

    // QTextDocument подрежда HTML таблицата, разделя я на страници
    // и номерира страниците - не е нужно да рисуваме сами.
    QTextDocument document;
    document.setHtml(ReportExport::toHtml(m_report));
    document.print(printer);
}

void ReportsTab::print()
{
    QPrinter printer(QPrinter::HighResolution);
    QPrintDialog dialog(&printer, this);
    dialog.setWindowTitle(QStringLiteral("Печат на справка"));
    if (dialog.exec() != QDialog::Accepted)
        return;
    printReport(&printer);
    showStatus(QStringLiteral("Справката е изпратена за печат."), false);
}

void ReportsTab::savePdf()
{
    const QString path = askSavePath(QStringLiteral("Запази като PDF"), QStringLiteral("pdf"),
                                     QStringLiteral("PDF документ (*.pdf)"));
    if (path.isEmpty())
        return;

    // Ако файлът вече съществува (потребителят е потвърдил презаписа),
    // го изтриваме първо. Не стане ли - най-често е отворен в програма за
    // PDF, която го е заключила, и записът също няма да успее.
    if (QFileInfo::exists(path) && !QFile::remove(path)) {
        showStatus(QStringLiteral("Файлът %1 не може да бъде презаписан - вероятно е отворен в друга програма.")
                       .arg(QDir::toNativeSeparators(path)),
                   true);
        return;
    }

    // Същият код като за печат, но "принтерът" е PDF файл.
    QPrinter printer(QPrinter::HighResolution);
    printer.setOutputFormat(QPrinter::PdfFormat);
    printer.setOutputFileName(path);
    printReport(&printer);

    if (QFileInfo::exists(path))
        showStatus(QStringLiteral("Записано: %1").arg(QDir::toNativeSeparators(path)), false);
    else
        showStatus(QStringLiteral("PDF файлът не е записан. Проверете дали папката е достъпна."), true);
}
