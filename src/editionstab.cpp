#include "editionstab.h"

#include "catalogimportdialog.h"
#include "categoriesdialog.h"
#include "categoryrepository.h"
#include "datetableitem.h"
#include "editiondialog.h"
#include "editionsummary.h"
#include "scandialog.h"

#include "tutorialdialog.h"
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QDragEnterEvent>
#include <QFile>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMimeData>
#include <QPushButton>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTableWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace {

enum Column { ColTitle, ColAuthor, ColCategory, ColYear, ColFormat, ColSize, ColAdded, ColumnCount };

// Размерът се подрежда като число, а не като текст ("9 MB" < "10 MB").
class SizeItem : public QTableWidgetItem
{
public:
    explicit SizeItem(qint64 bytes)
        : QTableWidgetItem(EditionFormat::humanSize(bytes))
        , m_bytes(bytes)
    {
    }
    bool operator<(const QTableWidgetItem &other) const override
    {
        return m_bytes < static_cast<const SizeItem &>(other).m_bytes;
    }

private:
    qint64 m_bytes;
};

} // namespace

EditionsTab::EditionsTab(bool readOnly, QWidget *parent)
    : QWidget(parent)
    , m_readOnly(readOnly)
{
    m_search = new QLineEdit;
    m_search->setPlaceholderText(QStringLiteral("Търси по заглавие, автор, ISBN, издател…"));
    m_search->setClearButtonEnabled(true);
    m_category = new QComboBox;
    m_format = new QComboBox;
    m_format->addItem(QStringLiteral("Всички"), QString());
    for (const QString &code : EditionFormat::allCodes())
        m_format->addItem(EditionFormat::displayName(code), code);

    auto *searchRow = new QHBoxLayout;
    searchRow->addWidget(m_search, 1);
    searchRow->addWidget(new QLabel(QStringLiteral("Категория:")));
    searchRow->addWidget(m_category);
    searchRow->addWidget(new QLabel(QStringLiteral("Формат:")));
    searchRow->addWidget(m_format);
    if (!readOnly)
        searchRow->addWidget(TutorialUi::showMeButton(QStringLiteral("upload")));

    m_table = new QTableWidget(0, ColumnCount);
    m_table->setHorizontalHeaderLabels({QStringLiteral("Заглавие"), QStringLiteral("Автор"),
                                        QStringLiteral("Категория"), QStringLiteral("Година"),
                                        QStringLiteral("Формат"), QStringLiteral("Размер"),
                                        QStringLiteral("Добавено")});
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->verticalHeader()->hide();
    m_table->horizontalHeader()->setSortIndicator(ColTitle, Qt::AscendingOrder); // от А към Я; Qt сам би започнал отзад напред
    m_table->horizontalHeader()->setSectionResizeMode(ColTitle, QHeaderView::Stretch);
    m_count = new QLabel;

    m_open = new QPushButton(QStringLiteral("Отвори"));
    m_saveCopy = new QPushButton(QStringLiteral("Запази копие…"));
    m_buttonRow = new QHBoxLayout;

    if (!readOnly) {
        auto *upload = new QPushButton(QStringLiteral("Качи файлове…"));
        upload->setToolTip(QStringLiteral("Може и да плъзнете файловете върху списъка"));
        m_edit = new QPushButton(QStringLiteral("Редактирай…"));
        m_delete = new QPushButton(QStringLiteral("Изтрий"));
        m_buttonRow->addWidget(upload);
        m_buttonRow->addWidget(m_edit);
        m_buttonRow->addWidget(m_delete);
        auto *importCsv = new QPushButton(QStringLiteral("Внеси списък…"));
        importCsv->setToolTip(QStringLiteral("Много книги наведнъж: таблица в Excel + папка с файловете"));
        m_buttonRow->addWidget(importCsv);
        auto *scan = new QPushButton(QStringLiteral("Сканирай книга…"));
        scan->setToolTip(QStringLiteral("Снимки на хартиена книга с уеб камерата -> PDF с разпознат текст"));
        m_buttonRow->addWidget(scan);
        connect(scan, &QPushButton::clicked, this, &EditionsTab::scanBook);
        connect(importCsv, &QPushButton::clicked, this, &EditionsTab::importCsv);
        connect(upload, &QPushButton::clicked, this, &EditionsTab::chooseFiles);
        connect(m_edit, &QPushButton::clicked, this, &EditionsTab::editSelected);
        connect(m_delete, &QPushButton::clicked, this, &EditionsTab::deleteSelected);
        setAcceptDrops(true);
    }
    m_buttonRow->addWidget(m_open);
    m_buttonRow->addWidget(m_saveCopy);
    m_buttonRow->addStretch();
    if (!readOnly) {
        auto *categories = new QPushButton(QStringLiteral("Категории…"));
        m_buttonRow->addWidget(categories);
        connect(categories, &QPushButton::clicked, this, &EditionsTab::manageCategories);
    }

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(searchRow);
    layout->addWidget(m_table, 1);
    layout->addWidget(m_count);
    layout->addLayout(m_buttonRow);

    connect(m_search, &QLineEdit::textChanged, this, &EditionsTab::refresh);
    connect(m_category, &QComboBox::currentIndexChanged, this, &EditionsTab::refresh);
    connect(m_format, &QComboBox::currentIndexChanged, this, &EditionsTab::refresh);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &EditionsTab::updateButtons);
    // Двойно щракване: библиотекарят редактира, студентът отваря.
    connect(m_table, &QTableWidget::cellDoubleClicked, this,
            readOnly ? &EditionsTab::openSelected : &EditionsTab::editSelected);
    connect(m_open, &QPushButton::clicked, this, &EditionsTab::openSelected);
    connect(m_saveCopy, &QPushButton::clicked, this, &EditionsTab::saveCopyOfSelected);
    connect(this, &EditionsTab::editionsChanged, this, &EditionsTab::reloadFilters);

    reloadFilters();
}

void EditionsTab::reloadFilters()
{
    const int keep = m_category->currentData().toInt();
    m_category->blockSignals(true);
    m_category->clear();
    m_category->addItem(QStringLiteral("Всички"), 0);
    for (const Category &c : CategoryRepository().all())
        m_category->addItem(c.name, c.id);
    m_category->setCurrentIndex(qMax(0, m_category->findData(keep)));
    m_category->blockSignals(false);
    refresh();
}

void EditionsTab::refresh()
{
    const int keepId = selectedId();
    EditionFilter filter;
    filter.text = m_search->text();
    filter.categoryId = m_category->currentData().toInt();
    filter.format = m_format->currentData().toString();
    QString error;
    const QList<EditionListItem> items = m_repository.search(filter, &error);
    if (!error.isEmpty())
        QMessageBox::warning(this, QStringLiteral("Материали"), error);

    m_table->setSortingEnabled(false);
    m_table->setRowCount(0);
    m_table->setRowCount(int(items.size()));
    for (int row = 0; row < items.size(); ++row) {
        const Edition &e = items.at(row).edition;
        auto *title = new QTableWidgetItem(e.title);
        title->setData(Qt::UserRole, e.id);
        title->setToolTip(e.fileName);
        m_table->setItem(row, ColTitle, title);
        m_table->setItem(row, ColAuthor, new QTableWidgetItem(e.author));
        m_table->setItem(row, ColCategory, new QTableWidgetItem(items.at(row).categoryName));
        auto *year = new QTableWidgetItem;
        if (e.year)
            year->setData(Qt::DisplayRole, e.year);
        m_table->setItem(row, ColYear, year);
        m_table->setItem(row, ColFormat, new QTableWidgetItem(e.format.toUpper()));
        m_table->setItem(row, ColSize, new SizeItem(e.fileSize));
        m_table->setItem(row, ColAdded, new DateTableItem(e.addedOn));
        if (e.id == keepId)
            m_table->selectRow(row);
    }
    m_table->setSortingEnabled(true);
    m_table->resizeColumnsToContents();
    m_table->horizontalHeader()->setSectionResizeMode(ColTitle, QHeaderView::Stretch);
    m_count->setText(QStringLiteral("Издания: %1").arg(items.size()));
    updateButtons();
}

int EditionsTab::selectedId() const
{
    const QList<QTableWidgetItem *> selected = m_table->selectedItems();
    return selected.isEmpty() ? 0 : m_table->item(selected.first()->row(), ColTitle)->data(Qt::UserRole).toInt();
}

void EditionsTab::updateButtons()
{
    const bool has = selectedId() != 0;
    for (QPushButton *b : {m_open, m_saveCopy, m_edit, m_delete})
        if (b)
            b->setEnabled(has);
}

void EditionsTab::chooseFiles()
{
    const QStringList paths = QFileDialog::getOpenFileNames(this, QStringLiteral("Качване на електронни издания"),
                                                            QString(), EditionFormat::fileDialogFilter());
    uploadFiles(paths);
}

void EditionsTab::uploadFiles(const QStringList &paths)
{
    int added = 0;
    QStringList problems;
    for (int i = 0; i < paths.size(); ++i) {
        QString error;
        auto prepared = m_repository.prepareFromFile(paths.at(i), &error);
        if (!prepared) {
            problems << QStringLiteral("%1: %2").arg(QFileInfo(paths.at(i)).fileName(), error);
            continue;
        }
        EditionDialog dialog(*prepared, this);
        if (paths.size() > 1)
            dialog.setWindowTitle(dialog.windowTitle() + QStringLiteral(" (%1 от %2)").arg(i + 1).arg(paths.size()));
        if (dialog.exec() != QDialog::Accepted)
            continue; // "Отказ" прескача само този файл
        Edition edition = dialog.edition();
        if (!m_repository.insert(edition, paths.at(i), &error)) {
            problems << QStringLiteral("%1: %2").arg(edition.fileName, error);
            continue;
        }
        ++added;
    }
    if (added > 0)
        emit editionsChanged();
    if (!problems.isEmpty())
        QMessageBox::warning(this, QStringLiteral("Качване"),
                             QStringLiteral("Качени: %1. Не са качени:\n\n%2").arg(added).arg(problems.join(QStringLiteral("\n\n"))));
}

void EditionsTab::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls())
        event->acceptProposedAction();
}

void EditionsTab::dropEvent(QDropEvent *event)
{
    QStringList paths;
    for (const QUrl &url : event->mimeData()->urls())
        if (url.isLocalFile())
            paths << url.toLocalFile();
    uploadFiles(paths);
}

void EditionsTab::editSelected()
{
    const auto edition = m_repository.findById(selectedId());
    if (!edition)
        return;
    EditionDialog dialog(*edition, this);
    if (dialog.exec() != QDialog::Accepted)
        return;
    QString error;
    if (!m_repository.update(dialog.edition(), &error)
        || (dialog.removeSummary() && !EditionSummaryRepository().remove(edition->id, &error)))
        QMessageBox::warning(this, dialog.windowTitle(), error);
    refresh();
}

void EditionsTab::deleteSelected()
{
    const auto edition = m_repository.findById(selectedId());
    if (!edition)
        return;
    if (QMessageBox::question(this, QStringLiteral("Изтриване"),
                              QStringLiteral("Да се изтрие ли „%1“ заедно с файла?\nДействието е необратимо.")
                                  .arg(edition->title),
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    QString error;
    if (!m_repository.remove(edition->id, &error))
        QMessageBox::warning(this, QStringLiteral("Изтриване"), error);
    refresh();
}

QString EditionsTab::exportToTemp(const Edition &edition, QString *errorMessage) const
{
    if (!m_repository.verifyFile(edition, errorMessage))
        return {};
    // Отделна подпапка за всяко издание - две книги с еднакво име на файла не се смесват.
    const QString dir = QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
                            .filePath(QStringLiteral("LibrarySystem/%1").arg(edition.id));
    QDir().mkpath(dir);
    // Името на файла е от потребителя - пазим само последната му част (без папки).
    const QString target = QDir(dir).filePath(QFileInfo(edition.fileName).fileName());
    QFile::remove(target);
    if (!QFile::copy(m_repository.filePath(edition), target)) {
        if (errorMessage)
            *errorMessage = QStringLiteral("Файлът не може да бъде копиран във временната папка.");
        return {};
    }
    return target;
}

void EditionsTab::openSelected()
{
    const auto edition = m_repository.findById(selectedId());
    if (!edition)
        return;
    QString error;
    const QString path = exportToTemp(*edition, &error);
    if (path.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Отваряне"), error);
        return;
    }
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(path)))
        QMessageBox::warning(this, QStringLiteral("Отваряне"),
                             QStringLiteral("Няма инсталирана програма за файлове %1.\nИзползвайте „Запази копие…“.")
                                 .arg(edition->format.toUpper()));
}

void EditionsTab::saveCopyOfSelected()
{
    const auto edition = m_repository.findById(selectedId());
    if (!edition)
        return;
    QString error;
    if (!m_repository.verifyFile(*edition, &error)) {
        QMessageBox::warning(this, QStringLiteral("Запазване"), error);
        return;
    }
    const QString target = QFileDialog::getSaveFileName(this, QStringLiteral("Запазване на копие"), edition->fileName);
    if (target.isEmpty())
        return;
    QFile::remove(target); // QFileDialog вече е попитал дали да се презапише
    if (!QFile::copy(m_repository.filePath(*edition), target))
        QMessageBox::warning(this, QStringLiteral("Запазване"), QStringLiteral("Файлът не може да бъде записан."));
}

void EditionsTab::importCsv()
{
    CatalogImportDialog dialog(m_repository, this);
    dialog.exec();
    if (dialog.importedCount() > 0)
        emit editionsChanged();
}

void EditionsTab::scanBook()
{
    ScanDialog scan(this);
    if (scan.exec() != QDialog::Accepted)
        return;
    const CoverGuess cover = scan.cover();
    // Файлът получава името на книгата (ако е познато от корицата).
    QString pdf = scan.pdfPath();
    if (!cover.title.isEmpty()) {
        QString name = cover.title.left(80);
        static const QRegularExpression unsafe(QStringLiteral("[\\\\/:*?\"<>|]"));
        name.replace(unsafe, QStringLiteral(" "));
        const QString renamed = QFileInfo(pdf).dir().filePath(name.simplified() + QStringLiteral(".pdf"));
        if (QFile::rename(pdf, renamed))
            pdf = renamed;
    }
    QString error;
    auto prepared = m_repository.prepareFromFile(pdf, &error);
    if (!prepared) {
        QMessageBox::warning(this, QStringLiteral("Сканиране"), error);
        return;
    }
    // Полетата в прозореца се попълват от разпознатото на корицата.
    if (!cover.title.isEmpty())
        prepared->title = cover.title;
    if (!cover.author.isEmpty())
        prepared->author = cover.author;
    if (!cover.isbn.isEmpty())
        prepared->isbn = cover.isbn;
    if (cover.year)
        prepared->year = cover.year;
    EditionDialog dialog(*prepared, this);
    if (dialog.exec() != QDialog::Accepted)
        return;
    Edition edition = dialog.edition();
    if (!m_repository.insert(edition, pdf, &error)) {
        QMessageBox::warning(this, QStringLiteral("Сканиране"), error);
        return;
    }
    emit editionsChanged();
}

void EditionsTab::manageCategories()
{
    CategoriesDialog(this).exec();
    reloadFilters();
}
