#include "readerstab.h"

#include "datetableitem.h"
#include "readerdialog.h"

#include <QCheckBox>
#include <QColor>
#include <QFont>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

namespace {

enum Column {
    ColReaderNo,
    ColLastName,
    ColFirstName,
    ColPhone,
    ColEmail,
    ColRegisteredOn,
    ColActiveLoans,
    ColOverdueLoans,
    ColumnCount
};

QTableWidgetItem *makeItem(const QString &text)
{
    return new QTableWidgetItem(text);
}

// Число в клетка - за правилно (числово) подреждане при клик върху колоната.
QTableWidgetItem *makeNumberItem(int value)
{
    auto *item = new QTableWidgetItem;
    item->setData(Qt::DisplayRole, value);
    item->setTextAlignment(Qt::AlignCenter);
    return item;
}

} // namespace

ReadersTab::ReadersTab(QWidget *parent)
    : QWidget(parent)
{
    m_searchEdit = new QLineEdit;
    m_searchEdit->setPlaceholderText(QStringLiteral("Търси по име, читателски №, телефон или имейл…"));
    m_searchEdit->setClearButtonEnabled(true);

    m_showAnonymized = new QCheckBox(QStringLiteral("Покажи анонимизираните"));

    auto *searchRow = new QHBoxLayout;
    searchRow->addWidget(m_searchEdit, 1);
    searchRow->addWidget(m_showAnonymized);

    m_table = new QTableWidget(0, ColumnCount);
    m_table->setHorizontalHeaderLabels({QStringLiteral("Чит. №"), QStringLiteral("Фамилия"),
                                        QStringLiteral("Име"), QStringLiteral("Телефон"),
                                        QStringLiteral("Имейл"), QStringLiteral("Регистриран"),
                                        QStringLiteral("Заети"), QStringLiteral("Просрочени")});
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->verticalHeader()->hide();
    m_table->setSortingEnabled(true);

    auto *addButton = new QPushButton(QStringLiteral("Нов читател"));
    m_editButton = new QPushButton(QStringLiteral("Редактирай"));
    m_deleteButton = new QPushButton(QStringLiteral("Изтрий"));
    m_deleteButton->setToolTip(QStringLiteral("Само за грешно въведени читатели без заемания"));
    m_anonymizeButton = new QPushButton(QStringLiteral("Анонимизирай…"));
    m_anonymizeButton->setToolTip(QStringLiteral(
        "Изтрива личните данни на читателя, но запазва заеманията за статистика"));

    auto *buttonRow = new QHBoxLayout;
    buttonRow->addWidget(addButton);
    buttonRow->addWidget(m_editButton);
    buttonRow->addWidget(m_deleteButton);
    buttonRow->addWidget(m_anonymizeButton);
    buttonRow->addStretch();

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(searchRow);
    layout->addWidget(m_table);
    layout->addLayout(buttonRow);

    connect(m_searchEdit, &QLineEdit::textChanged, this, &ReadersTab::refresh);
    connect(m_showAnonymized, &QCheckBox::toggled, this, &ReadersTab::refresh);
    connect(addButton, &QPushButton::clicked, this, &ReadersTab::addReader);
    connect(m_editButton, &QPushButton::clicked, this, &ReadersTab::editSelected);
    connect(m_deleteButton, &QPushButton::clicked, this, &ReadersTab::deleteSelected);
    connect(m_anonymizeButton, &QPushButton::clicked, this, &ReadersTab::anonymizeSelected);
    connect(m_table, &QTableWidget::cellDoubleClicked, this, &ReadersTab::editSelected);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &ReadersTab::updateButtons);

    refresh();
}

void ReadersTab::refresh()
{
    ReaderFilter filter;
    filter.text = m_searchEdit->text();
    filter.includeAnonymized = m_showAnonymized->isChecked();

    QString error;
    const QList<ReaderListItem> items = m_repository.search(filter, &error);
    if (!error.isEmpty())
        QMessageBox::warning(this, QStringLiteral("Грешка при търсене"), error);

    m_table->setSortingEnabled(false);
    m_table->setRowCount(0);
    m_table->setRowCount(items.size());

    for (int row = 0; row < items.size(); ++row) {
        const ReaderListItem &item = items.at(row);
        const Reader &r = item.reader;

        auto *numberItem = makeItem(r.readerNo);
        numberItem->setData(Qt::UserRole, r.id);
        m_table->setItem(row, ColReaderNo, numberItem);
        m_table->setItem(row, ColLastName, makeItem(r.lastName));
        m_table->setItem(row, ColFirstName, makeItem(r.firstName));
        m_table->setItem(row, ColPhone, makeItem(r.phone));
        m_table->setItem(row, ColEmail, makeItem(r.email));

        // Показва се като "dd.MM.yyyy", подрежда се хронологично.
        m_table->setItem(row, ColRegisteredOn, new DateTableItem(r.registeredOn));

        m_table->setItem(row, ColActiveLoans, makeNumberItem(item.activeLoans));

        // Просрочените се открояват в червено - библиотекарят ги вижда веднага.
        auto *overdueItem = makeNumberItem(item.overdueLoans);
        if (item.overdueLoans > 0) {
            overdueItem->setForeground(QColor(0xB0, 0x30, 0x30));
            QFont bold = overdueItem->font();
            bold.setBold(true);
            overdueItem->setFont(bold);
        }
        m_table->setItem(row, ColOverdueLoans, overdueItem);

        // Анонимизираните - в сиво.
        if (r.isAnonymized()) {
            for (int col = 0; col < ColumnCount; ++col)
                m_table->item(row, col)->setForeground(QColor(0x75, 0x75, 0x75));
        }
    }

    m_table->setSortingEnabled(true);
    m_table->resizeColumnsToContents();
    m_table->horizontalHeader()->setSectionResizeMode(ColEmail, QHeaderView::Stretch);
    updateButtons();
}

int ReadersTab::selectedReaderId() const
{
    const QList<QTableWidgetItem *> selected = m_table->selectedItems();
    if (selected.isEmpty())
        return 0;
    return m_table->item(selected.first()->row(), ColReaderNo)->data(Qt::UserRole).toInt();
}

void ReadersTab::updateButtons()
{
    const std::optional<Reader> reader = m_repository.findById(selectedReaderId());
    const bool editable = reader && !reader->isAnonymized();
    m_editButton->setEnabled(editable);
    m_deleteButton->setEnabled(reader.has_value());
    m_anonymizeButton->setEnabled(editable);
}

void ReadersTab::addReader()
{
    ReaderDialog dialog(Reader{}, this);
    if (dialog.exec() == QDialog::Accepted)
        refresh();
}

void ReadersTab::editSelected()
{
    const std::optional<Reader> reader = m_repository.findById(selectedReaderId());
    if (!reader || reader->isAnonymized())
        return; // двоен клик върху анонимизиран читател не прави нищо
    ReaderDialog dialog(*reader, this);
    if (dialog.exec() == QDialog::Accepted)
        refresh();
}

void ReadersTab::deleteSelected()
{
    const std::optional<Reader> reader = m_repository.findById(selectedReaderId());
    if (!reader)
        return;

    const auto answer = QMessageBox::question(
        this, QStringLiteral("Изтриване"),
        QStringLiteral("Да бъде ли изтрит читателят %1 (№ %2)?").arg(reader->fullName(), reader->readerNo));
    if (answer != QMessageBox::Yes)
        return;

    QString error;
    if (!m_repository.remove(reader->id, &error))
        QMessageBox::warning(this, QStringLiteral("Читателят не е изтрит"), error);
    refresh();
}

void ReadersTab::anonymizeSelected()
{
    const std::optional<Reader> reader = m_repository.findById(selectedReaderId());
    if (!reader)
        return;

    // Необратимо действие - ясно предупреждение и бутон "Не" по подразбиране.
    const auto answer = QMessageBox::warning(
        this, QStringLiteral("Анонимизиране"),
        QStringLiteral("Личните данни на %1 (№ %2) ще бъдат изтрити:\n"
                       "име, фамилия, телефон, имейл и читателски номер.\n\n"
                       "Заеманията му остават в системата без връзка с него - за статистика.\n\n"
                       "Действието НЕ може да бъде отменено. Продължаване?")
            .arg(reader->fullName(), reader->readerNo),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes)
        return;

    QString error;
    if (!m_repository.anonymize(reader->id, &error))
        QMessageBox::warning(this, QStringLiteral("Читателят не е анонимизиран"), error);
    refresh();
}
