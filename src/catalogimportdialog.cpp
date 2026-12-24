#include "catalogimportdialog.h"

#include "editionrepository.h"
#include "reportexport.h"

#include "tutorialdialog.h"
#include <QApplication>

#include <QFile>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSet>
#include <QTableWidget>
#include <QVBoxLayout>

namespace {
enum Column { ColLine, ColTitle, ColAuthor, ColCategory, ColFile, ColStatus, ColumnCount };
}

CatalogImportDialog::CatalogImportDialog(const EditionRepository &repository, QWidget *parent)
    : QDialog(parent)
    , m_repository(repository)
{
    setWindowTitle(QStringLiteral("Внасяне на много книги наведнъж"));
    resize(1000, 560);

    // Обяснение на прост език, стъпка по стъпка - без технически термини.
    auto *help = new QLabel(QStringLiteral(
        "<ol style='margin-left:-20px'>"
        "<li>Запазете празната таблица (шаблона) <b>в папката с книгите</b> и я отворете с Excel.</li>"
        "<li>Всеки ред е една книга. В колона <b>„файл“</b> напишете името на файла, напр. "
        "<i>Под игото.epub</i>. Другите колони (заглавие, автор, категория…) може да оставите "
        "празни - програмата ги чете от самата книга.</li>"
        "<li>Запазете таблицата (File → Save, формат CSV) и я изберете тук.</li>"
        "<li>Проверете списъка: <span style='color:#2E7D32'>зелените</span> редове ще се внесат, "
        "<span style='color:#B03030'>червените</span> - не (причината е написана до тях).</li>"
        "</ol>"));
    help->setWordWrap(true);

    auto *templ = new QPushButton(QStringLiteral("1. Запази празна таблица…"));
    auto *choose = new QPushButton(QStringLiteral("3. Избери попълнената таблица…"));
    auto *top = new QHBoxLayout;
    top->addWidget(templ);
    top->addWidget(choose);
    top->addStretch();
    top->addWidget(TutorialUi::showMeButton(QStringLiteral("import")));

    m_table = new QTableWidget(0, ColumnCount);
    m_table->setHorizontalHeaderLabels({QStringLiteral("Ред"), QStringLiteral("Заглавие"), QStringLiteral("Автор"),
                                        QStringLiteral("Категория"), QStringLiteral("Файл"), QStringLiteral("Резултат")});
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->verticalHeader()->hide();
    m_table->horizontalHeader()->setSectionResizeMode(ColStatus, QHeaderView::Stretch);
    m_summary = new QLabel;
    m_summary->setWordWrap(true);

    m_importButton = new QPushButton(QStringLiteral("4. Внеси"));
    m_importButton->setEnabled(false);
    auto *close = new QPushButton(QStringLiteral("Затвори"));
    for (QPushButton *b : {choose, templ, m_importButton, close})
        b->setAutoDefault(false);
    auto *bottom = new QHBoxLayout;
    bottom->addWidget(m_summary, 1);
    bottom->addWidget(m_importButton);
    bottom->addWidget(close);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(help);
    layout->addLayout(top);
    layout->addWidget(m_table, 1);
    layout->addLayout(bottom);

    connect(choose, &QPushButton::clicked, this, &CatalogImportDialog::chooseCsv);
    connect(templ, &QPushButton::clicked, this, &CatalogImportDialog::saveTemplate);
    connect(m_importButton, &QPushButton::clicked, this, &CatalogImportDialog::runImport);
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
}

void CatalogImportDialog::chooseCsv()
{
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Попълнената таблица"), QString(),
                                                      QStringLiteral("Таблица CSV (*.csv *.txt)"));
    if (path.isEmpty())
        return;
    QString error;
    m_rows = CatalogImport::preview(path, m_repository, &error);
    if (!error.isEmpty())
        QMessageBox::warning(this, windowTitle(), error);
    showRows();
}

void CatalogImportDialog::showRows()
{
    const QColor red(0xB0, 0x30, 0x30), green(0x2E, 0x7D, 0x32);
    int ready = 0, newCategories = 0, done = 0;
    QSet<QString> newNames;
    m_table->setRowCount(int(m_rows.size()));
    for (int i = 0; i < m_rows.size(); ++i) {
        const ImportRow &row = m_rows.at(i);
        const bool imported = row.error.isEmpty() && row.edition.id > 0;
        m_table->setItem(i, ColLine, new QTableWidgetItem(QString::number(row.line)));
        m_table->setItem(i, ColTitle, new QTableWidgetItem(row.edition.title));
        m_table->setItem(i, ColAuthor, new QTableWidgetItem(row.edition.author));
        m_table->setItem(i, ColCategory, new QTableWidgetItem(
            row.categoryName + (row.newCategory && !imported ? QStringLiteral(" (нова)") : QString())));
        m_table->setItem(i, ColFile, new QTableWidgetItem(row.edition.fileName));
        auto *status = new QTableWidgetItem(!row.error.isEmpty() ? row.error
                                            : imported            ? QStringLiteral("Внесено")
                                                                  : QStringLiteral("Готово за внасяне"));
        status->setForeground(row.error.isEmpty() ? green : red);
        status->setToolTip(status->text());
        m_table->setItem(i, ColStatus, status);
        if (row.error.isEmpty() && !imported) {
            ++ready;
            if (row.newCategory)
                newNames.insert(row.categoryName.toLower());
        }
        if (imported)
            ++done;
    }
    newCategories = int(newNames.size());
    m_table->resizeColumnsToContents();
    m_table->horizontalHeader()->setSectionResizeMode(ColStatus, QHeaderView::Stretch);
    m_importButton->setEnabled(ready > 0);
    m_importButton->setText(ready == 1 ? QStringLiteral("4. Внеси 1 книга")
                                       : QStringLiteral("4. Внеси %1 книги").arg(ready));
    m_summary->setText(done > 0 ? QStringLiteral("Внесени: %1. С грешка: %2.").arg(done).arg(m_rows.size() - done)
                                : QStringLiteral("Книги в таблицата: %1. Ще се внесат: %2. С проблем: %3.%4")
                                      .arg(m_rows.size()).arg(ready).arg(m_rows.size() - ready)
                                      .arg(newCategories > 0 ? QStringLiteral(" Нови категории: %1.").arg(newCategories)
                                                             : QString()));
}

void CatalogImportDialog::runImport()
{
    m_importButton->setEnabled(false);
    QApplication::setOverrideCursor(Qt::WaitCursor);
    m_imported += CatalogImport::importRows(m_rows, m_repository);
    QApplication::restoreOverrideCursor();
    showRows();
    m_importButton->setEnabled(false); // внесеното не се внася втори път
}

void CatalogImportDialog::saveTemplate()
{
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Запазете таблицата в папката с книгите"),
                                                      QStringLiteral("knigi.csv"), QStringLiteral("Таблица CSV (*.csv)"));
    if (path.isEmpty())
        return;
    QFile file(path);
    // UTF-8 с BOM - така Excel разпознава кирилицата.
    if (!file.open(QIODevice::WriteOnly) || file.write("\xEF\xBB\xBF" + CatalogImport::templateCsv(ReportExport::systemCsvSeparator()).toUtf8()) < 0)
        QMessageBox::warning(this, windowTitle(), QStringLiteral("Файлът не може да бъде записан."));
}
