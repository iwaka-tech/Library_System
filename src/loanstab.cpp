#include "loanstab.h"

#include "datetableitem.h"
#include "loanrules.h"
#include "materialrepository.h"
#include "readerrepository.h"

#include <QApplication>
#include <QComboBox>
#include <QCompleter>
#include <QDateEdit>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QStringListModel>
#include <QTableWidget>
#include <QVBoxLayout>

namespace {

enum Column {
    ColInventoryNo,
    ColTitle,
    ColReaderNo,
    ColReader,
    ColLoanDate,
    ColDueDate,
    ColReturnDate,
    ColRenewals,
    ColOverdue,
    ColumnCount
};

// Подсказките изглеждат като "R-00001 — Мария Петрова". Номерът е преди
// " — "; ако потребителят е написал само номер, връща целия текст.
const QString kSeparator = QStringLiteral(" — ");

QString keyFromText(const QString &text)
{
    return text.section(kSeparator, 0, 0).trimmed();
}

QString formatDate(const QDate &date)
{
    return date.toString(QStringLiteral("dd.MM.yyyy"));
}

QTableWidgetItem *makeItem(const QString &text)
{
    return new QTableWidgetItem(text);
}

QCompleter *makeCompleter(QObject *parent)
{
    auto *completer = new QCompleter(new QStringListModel(parent), parent);
    completer->setCaseSensitivity(Qt::CaseInsensitive);
    completer->setFilterMode(Qt::MatchContains); // търси и по средата: "игото" намира "INV-1 — Под игото"
    return completer;
}

void setCompleterItems(QCompleter *completer, const QStringList &items)
{
    static_cast<QStringListModel *>(completer->model())->setStringList(items);
}

// Малък прозорец за избор на реалната дата на връщане.
// Позволени дати: от деня на заемането до днес (БП-2).
std::optional<QDate> askReturnDate(QWidget *parent, const QString &title, const QDate &loanDate)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(QStringLiteral("Връщане на материал"));

    auto *dateEdit = new QDateEdit(QDate::currentDate());
    dateEdit->setCalendarPopup(true);
    dateEdit->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));
    dateEdit->setDateRange(loanDate, QDate::currentDate());

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Върни"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отказ"));
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    auto *form = new QFormLayout(&dialog);
    form->addRow(new QLabel(QStringLiteral("„%1“").arg(title)));
    form->addRow(QStringLiteral("Дата на връщане:"), dateEdit);
    form->addRow(buttons);

    if (dialog.exec() != QDialog::Accepted)
        return std::nullopt;
    return dateEdit->date();
}

} // namespace

LoansTab::LoansTab(QWidget *parent)
    : QWidget(parent)
{
    // ----- Заемане -----
    m_readerEdit = new QLineEdit;
    m_readerEdit->setPlaceholderText(QStringLiteral("читателски № или име"));
    m_readerCompleter = makeCompleter(this);
    m_readerEdit->setCompleter(m_readerCompleter);

    m_readerInfo = new QLabel;
    m_readerInfo->setWordWrap(true);

    m_lendMaterialEdit = new QLineEdit;
    m_lendMaterialEdit->setPlaceholderText(QStringLiteral("инвентарен № или заглавие, после Enter"));
    m_availableCompleter = makeCompleter(this);
    m_lendMaterialEdit->setCompleter(m_availableCompleter);

    auto *lendButton = new QPushButton(QStringLiteral("Заеми"));

    auto *lendForm = new QFormLayout;
    lendForm->addRow(QStringLiteral("Читател:"), m_readerEdit);
    lendForm->addRow(QString(), m_readerInfo);
    lendForm->addRow(QStringLiteral("Материал:"), m_lendMaterialEdit);
    lendForm->addRow(QString(), lendButton);
    auto *lendBox = new QGroupBox(QStringLiteral("Заемане"));
    lendBox->setLayout(lendForm);

    // ----- Връщане -----
    m_returnMaterialEdit = new QLineEdit;
    m_returnMaterialEdit->setPlaceholderText(QStringLiteral("инвентарен № или заглавие, после Enter"));
    m_borrowedCompleter = makeCompleter(this);
    m_returnMaterialEdit->setCompleter(m_borrowedCompleter);

    auto *returnButton = new QPushButton(QStringLiteral("Върни днес"));

    auto *returnForm = new QFormLayout;
    returnForm->addRow(QStringLiteral("Материал:"), m_returnMaterialEdit);
    returnForm->addRow(QString(), returnButton);
    auto *returnBox = new QGroupBox(QStringLiteral("Връщане"));
    returnBox->setLayout(returnForm);

    auto *quickRow = new QHBoxLayout;
    quickRow->addWidget(lendBox, 3);
    quickRow->addWidget(returnBox, 2);

    // Ред за резултата от последното действие.
    m_messageLabel = new QLabel;
    m_messageLabel->setWordWrap(true);
    QFont messageFont = m_messageLabel->font();
    messageFont.setPointSizeF(messageFont.pointSizeF() * 1.15);
    m_messageLabel->setFont(messageFont);

    // ----- Списък -----
    m_searchEdit = new QLineEdit;
    m_searchEdit->setPlaceholderText(QStringLiteral("Търси по заглавие, инв. №, читател…"));
    m_searchEdit->setClearButtonEnabled(true);

    m_statusFilter = new QComboBox;
    m_statusFilter->addItem(QStringLiteral("Невърнати"), int(LoanFilter::Status::Active));
    m_statusFilter->addItem(QStringLiteral("Просрочени"), int(LoanFilter::Status::Overdue));
    m_statusFilter->addItem(QStringLiteral("Върнати"), int(LoanFilter::Status::Returned));
    m_statusFilter->addItem(QStringLiteral("Всички"), int(LoanFilter::Status::All));

    auto *filterRow = new QHBoxLayout;
    filterRow->addWidget(m_searchEdit, 1);
    filterRow->addWidget(new QLabel(QStringLiteral("Показване:")));
    filterRow->addWidget(m_statusFilter);

    m_table = new QTableWidget(0, ColumnCount);
    m_table->setHorizontalHeaderLabels({QStringLiteral("Инв. №"), QStringLiteral("Заглавие"),
                                        QStringLiteral("Чит. №"), QStringLiteral("Читател"),
                                        QStringLiteral("Заето"), QStringLiteral("Срок"),
                                        QStringLiteral("Върнато"), QStringLiteral("Подн."),
                                        QStringLiteral("Просрочие")});
    // Кратките заглавия пестят място за заглавието на материала;
    // пълното обяснение е в подсказката при задържане на мишката.
    m_table->horizontalHeaderItem(ColRenewals)->setToolTip(
        QStringLiteral("Брой подновявания (най-много %1)").arg(LoanRules::MaxRenewals));
    m_table->horizontalHeaderItem(ColOverdue)->setToolTip(QStringLiteral("Просрочие в дни"));
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->verticalHeader()->hide();
    m_table->setSortingEnabled(true);

    m_returnButton = new QPushButton(QStringLiteral("Върни с дата…"));
    m_returnButton->setToolTip(QStringLiteral("Връщане с реалната дата, напр. ако книгата е оставена по-рано"));
    m_renewButton = new QPushButton(QStringLiteral("Поднови"));
    m_renewButton->setToolTip(QStringLiteral("Удължава срока (до %1 пъти, само ако не е просрочено)")
                                  .arg(LoanRules::MaxRenewals));

    auto *buttonRow = new QHBoxLayout;
    buttonRow->addWidget(m_returnButton);
    buttonRow->addWidget(m_renewButton);
    buttonRow->addStretch();

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(quickRow);
    layout->addWidget(m_messageLabel);
    layout->addLayout(filterRow);
    layout->addWidget(m_table, 1);
    layout->addLayout(buttonRow);

    // ----- Връзки -----
    connect(m_readerEdit, &QLineEdit::textChanged, this, &LoansTab::updateReaderInfo);
    // Enter в полето за читател -> курсорът отива на полето за материал.
    connect(m_readerEdit, &QLineEdit::returnPressed, this, [this] { m_lendMaterialEdit->setFocus(); });
    connect(m_lendMaterialEdit, &QLineEdit::returnPressed, this, &LoansTab::quickLend);
    connect(lendButton, &QPushButton::clicked, this, &LoansTab::quickLend);
    connect(m_returnMaterialEdit, &QLineEdit::returnPressed, this, &LoansTab::quickReturn);
    connect(returnButton, &QPushButton::clicked, this, &LoansTab::quickReturn);

    connect(m_searchEdit, &QLineEdit::textChanged, this, &LoansTab::refreshTable);
    connect(m_statusFilter, &QComboBox::currentIndexChanged, this, &LoansTab::refreshTable);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &LoansTab::updateButtons);
    connect(m_returnButton, &QPushButton::clicked, this, &LoansTab::returnSelectedWithDate);
    connect(m_renewButton, &QPushButton::clicked, this, &LoansTab::renewSelected);

    refresh();
}

// ---------------------------------------------------------------------

void LoansTab::refresh()
{
    refreshCompleters();
    updateReaderInfo();
    refreshTable();
}

void LoansTab::refreshCompleters()
{
    // Читатели (без анонимизираните): "R-00001 — Мария Петрова"
    QStringList readers;
    for (const ReaderListItem &item : ReaderRepository().search(ReaderFilter{}))
        readers << item.reader.readerNo + kSeparator + item.reader.fullName();
    setCompleterItems(m_readerCompleter, readers);

    // За заемане - само свободните; за връщане - само заетите.
    auto materialItems = [](MaterialFilter::Status status) {
        MaterialFilter filter;
        filter.status = status;
        QStringList items;
        for (const MaterialListItem &item : MaterialRepository().search(filter))
            items << item.material.inventoryNo + kSeparator + item.material.title;
        return items;
    };
    setCompleterItems(m_availableCompleter, materialItems(MaterialFilter::Status::Available));
    setCompleterItems(m_borrowedCompleter, materialItems(MaterialFilter::Status::Borrowed));
}

void LoansTab::showMessage(const QString &text, MessageKind kind)
{
    QString color;
    switch (kind) {
    case MessageKind::Success: color = QStringLiteral("#2E7D32"); break; // зелено
    case MessageKind::Warning: color = QStringLiteral("#E65100"); break; // оранжево
    case MessageKind::Error:   color = QStringLiteral("#B03030"); break; // червено
    }
    m_messageLabel->setStyleSheet(QStringLiteral("color: %1; font-weight: bold;").arg(color));
    m_messageLabel->setText(text);
    if (kind == MessageKind::Error)
        QApplication::beep(); // звуков сигнал - полезно, ако библиотекарят гледа книгите, не екрана
}

void LoansTab::updateReaderInfo()
{
    // Още докато се пише номерът, показваме кой е читателят и дали може да
    // заема - библиотекарят вижда проблема, преди да сканира книгите.
    const QString readerNo = keyFromText(m_readerEdit->text());
    if (readerNo.isEmpty()) {
        m_readerInfo->setStyleSheet(QString());
        m_readerInfo->setText(QStringLiteral("—"));
        return;
    }

    const std::optional<Reader> reader = ReaderRepository().findByReaderNo(readerNo);
    if (!reader) {
        m_readerInfo->setStyleSheet(QStringLiteral("color: #757575;"));
        m_readerInfo->setText(QStringLiteral("Няма читател с номер „%1“.").arg(readerNo));
        return;
    }

    const QDate today = QDate::currentDate();
    const int active = m_service.activeLoanCount(reader->id);
    const int overdue = m_service.overdueLoanCount(reader->id, today);

    QString text = QStringLiteral("%1 · заети %2 от %3").arg(reader->fullName()).arg(active).arg(LoanRules::MaxActiveLoans);
    QString style;
    if (reader->isAnonymized()) {
        text = QStringLiteral("Анонимизиран читател - не може да заема.");
        style = QStringLiteral("color: #B03030;");
    } else if (overdue > 0) {
        text += QStringLiteral(" · %1 просрочен(и) - не може да заема, докато не ги върне").arg(overdue);
        style = QStringLiteral("color: #B03030; font-weight: bold;");
    } else if (active >= LoanRules::MaxActiveLoans) {
        text += QStringLiteral(" · достигнат е лимитът");
        style = QStringLiteral("color: #B03030; font-weight: bold;");
    }
    m_readerInfo->setStyleSheet(style);
    m_readerInfo->setText(text);
}

void LoansTab::quickLend()
{
    const QString readerNo = keyFromText(m_readerEdit->text());
    const QString inventoryNo = keyFromText(m_lendMaterialEdit->text());

    if (readerNo.isEmpty()) {
        showMessage(QStringLiteral("Първо въведете читателя."), MessageKind::Error);
        m_readerEdit->setFocus();
        return;
    }
    if (inventoryNo.isEmpty()) {
        showMessage(QStringLiteral("Въведете инвентарния номер на материала."), MessageKind::Error);
        m_lendMaterialEdit->setFocus();
        return;
    }

    const std::optional<Reader> reader = ReaderRepository().findByReaderNo(readerNo);
    if (!reader) {
        showMessage(QStringLiteral("Няма читател с номер „%1“.").arg(readerNo), MessageKind::Error);
        m_readerEdit->setFocus();
        return;
    }
    const std::optional<Material> material = MaterialRepository().findByInventoryNo(inventoryNo);
    if (!material) {
        showMessage(QStringLiteral("Няма материал с инвентарен номер „%1“.").arg(inventoryNo), MessageKind::Error);
        m_lendMaterialEdit->selectAll();
        return;
    }

    QString error;
    if (!m_service.lend(material->id, reader->id, QDate::currentDate(), &error)) {
        showMessage(error, MessageKind::Error);
        m_lendMaterialEdit->selectAll();
        return;
    }

    const Loan loan = *m_service.activeLoanForMaterial(material->id);
    showMessage(QStringLiteral("✔ „%1“ е зает от %2. Срок за връщане: %3.")
                    .arg(material->title, reader->fullName(), formatDate(loan.dueDate)),
                MessageKind::Success);

    // Читателят остава - често взема няколко книги наведнъж.
    m_lendMaterialEdit->clear();
    m_lendMaterialEdit->setFocus();
    refresh();
}

void LoansTab::quickReturn()
{
    const QString inventoryNo = keyFromText(m_returnMaterialEdit->text());
    if (inventoryNo.isEmpty()) {
        showMessage(QStringLiteral("Въведете инвентарния номер на връщания материал."), MessageKind::Error);
        return;
    }

    const std::optional<Material> material = MaterialRepository().findByInventoryNo(inventoryNo);
    if (!material) {
        showMessage(QStringLiteral("Няма материал с инвентарен номер „%1“.").arg(inventoryNo), MessageKind::Error);
        m_returnMaterialEdit->selectAll();
        return;
    }
    const std::optional<Loan> loan = m_service.activeLoanForMaterial(material->id);
    if (!loan) {
        showMessage(QStringLiteral("„%1“ не е зает - няма какво да се връща.").arg(material->title), MessageKind::Error);
        m_returnMaterialEdit->selectAll();
        return;
    }

    const QDate today = QDate::currentDate();
    QString error;
    const std::optional<int> overdue = m_service.returnLoan(loan->id, today, today, &error);
    if (!overdue) {
        showMessage(error, MessageKind::Error);
        return;
    }

    const std::optional<Reader> reader = ReaderRepository().findById(loan->readerId);
    const QString readerName = reader ? reader->fullName() : QString();
    if (*overdue > 0)
        showMessage(QStringLiteral("⚠ „%1“ е върнат от %2 с %3 дни просрочие.")
                        .arg(material->title, readerName).arg(*overdue),
                    MessageKind::Warning);
    else
        showMessage(QStringLiteral("✔ „%1“ е върнат от %2 в срок.").arg(material->title, readerName),
                    MessageKind::Success);

    m_returnMaterialEdit->clear();
    m_returnMaterialEdit->setFocus();
    refresh();
}

// ---------------------------------------------------------------------

void LoansTab::refreshTable()
{
    LoanFilter filter;
    filter.text = m_searchEdit->text();
    filter.status = LoanFilter::Status(m_statusFilter->currentData().toInt());

    QString error;
    const QList<LoanListItem> items = m_service.search(filter, QDate::currentDate(), &error);
    if (!error.isEmpty())
        showMessage(error, MessageKind::Error);

    m_table->setSortingEnabled(false);
    m_table->setRowCount(0);
    m_table->setRowCount(items.size());

    const QColor red(0xB0, 0x30, 0x30);
    for (int row = 0; row < items.size(); ++row) {
        const LoanListItem &item = items.at(row);

        auto *inventoryItem = makeItem(item.inventoryNo);
        inventoryItem->setData(Qt::UserRole, item.loan.id);
        m_table->setItem(row, ColInventoryNo, inventoryItem);
        m_table->setItem(row, ColTitle, makeItem(item.title));
        m_table->setItem(row, ColReaderNo, makeItem(item.readerNo));
        m_table->setItem(row, ColReader, makeItem(item.readerName));
        m_table->setItem(row, ColLoanDate, new DateTableItem(item.loan.loanDate));
        m_table->setItem(row, ColDueDate, new DateTableItem(item.loan.dueDate));
        m_table->setItem(row, ColReturnDate, new DateTableItem(item.loan.returnDate));

        auto *renewalsItem = new QTableWidgetItem;
        renewalsItem->setData(Qt::DisplayRole, item.loan.renewalCount);
        renewalsItem->setTextAlignment(Qt::AlignCenter);
        m_table->setItem(row, ColRenewals, renewalsItem);

        auto *overdueItem = new QTableWidgetItem;
        overdueItem->setTextAlignment(Qt::AlignCenter);
        if (item.overdueDays > 0) {
            overdueItem->setData(Qt::DisplayRole, item.overdueDays);
            overdueItem->setForeground(red);
            QFont bold = overdueItem->font();
            bold.setBold(true);
            overdueItem->setFont(bold);
            // Невърнат и просрочен -> срокът също в червено.
            if (!item.loan.isReturned())
                m_table->item(row, ColDueDate)->setForeground(red);
        }
        m_table->setItem(row, ColOverdue, overdueItem);
    }

    m_table->setSortingEnabled(true);
    m_table->resizeColumnsToContents();
    m_table->horizontalHeader()->setSectionResizeMode(ColTitle, QHeaderView::Stretch);
    updateButtons();
}

int LoansTab::selectedLoanId() const
{
    const QList<QTableWidgetItem *> selected = m_table->selectedItems();
    if (selected.isEmpty())
        return 0;
    return m_table->item(selected.first()->row(), ColInventoryNo)->data(Qt::UserRole).toInt();
}

void LoansTab::updateButtons()
{
    // Действията имат смисъл само за невърнато заемане.
    const std::optional<Loan> loan = m_service.findById(selectedLoanId());
    const bool active = loan && !loan->isReturned();
    m_returnButton->setEnabled(active);
    m_renewButton->setEnabled(active);
}

void LoansTab::returnSelectedWithDate()
{
    const std::optional<Loan> loan = m_service.findById(selectedLoanId());
    if (!loan || loan->isReturned())
        return;
    const std::optional<Material> material = MaterialRepository().findById(loan->materialId);
    const QString title = material ? material->title : QString();

    const std::optional<QDate> returnDate = askReturnDate(this, title, loan->loanDate);
    if (!returnDate)
        return;

    QString error;
    const std::optional<int> overdue = m_service.returnLoan(loan->id, *returnDate, QDate::currentDate(), &error);
    if (!overdue) {
        QMessageBox::warning(this, QStringLiteral("Връщането не е записано"), error);
        return;
    }
    if (*overdue > 0)
        showMessage(QStringLiteral("⚠ „%1“ е върнат на %2 с %3 дни просрочие.")
                        .arg(title, formatDate(*returnDate)).arg(*overdue),
                    MessageKind::Warning);
    else
        showMessage(QStringLiteral("✔ „%1“ е върнат на %2 в срок.").arg(title, formatDate(*returnDate)),
                    MessageKind::Success);
    refresh();
}

void LoansTab::renewSelected()
{
    const std::optional<Loan> loan = m_service.findById(selectedLoanId());
    if (!loan)
        return;
    const std::optional<Material> material = MaterialRepository().findById(loan->materialId);
    const QString title = material ? material->title : QString();

    QString error;
    const std::optional<QDate> newDue = m_service.renew(loan->id, QDate::currentDate(), &error);
    if (!newDue) {
        showMessage(error, MessageKind::Error);
        return;
    }
    showMessage(QStringLiteral("✔ „%1“ е подновен. Нов срок: %2 (подновяване %3 от %4).")
                    .arg(title, formatDate(*newDue))
                    .arg(loan->renewalCount + 1)
                    .arg(LoanRules::MaxRenewals),
                MessageKind::Success);
    refresh();
}
