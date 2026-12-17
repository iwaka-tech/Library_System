#include "categoriesdialog.h"

#include "tutorialdialog.h"
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

namespace {

enum Column { ColName, ColCount, ColumnCount };

// Пита за име на категория. Връща false при "Отказ".
bool askName(QWidget *parent, const QString &title, QString &name)
{
    QInputDialog dialog(parent);
    dialog.setWindowTitle(title);
    dialog.setLabelText(QStringLiteral("Име на категорията:"));
    dialog.setTextValue(name);
    dialog.setOkButtonText(QStringLiteral("Запази"));
    dialog.setCancelButtonText(QStringLiteral("Отказ"));
    if (dialog.exec() != QDialog::Accepted)
        return false;
    name = dialog.textValue();
    return true;
}

} // namespace

CategoriesDialog::CategoriesDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Категории"));
    resize(460, 380);

    m_table = new QTableWidget(0, ColumnCount);
    m_table->setHorizontalHeaderLabels({QStringLiteral("Категория"), QStringLiteral("Материали")});
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->verticalHeader()->hide();
    m_table->horizontalHeader()->setSectionResizeMode(ColName, QHeaderView::Stretch);

    auto *addButton = new QPushButton(QStringLiteral("Добави…"));
    m_renameButton = new QPushButton(QStringLiteral("Преименувай…"));
    m_removeButton = new QPushButton(QStringLiteral("Изтрий"));
    auto *closeButton = new QPushButton(QStringLiteral("Затвори"));
    // В QDialog бутоните стават "по подразбиране" за Enter - тук не искаме
    // случаен Enter да добави или изтрие категория.
    for (QPushButton *button : {addButton, m_renameButton, m_removeButton, closeButton})
        button->setAutoDefault(false);

    auto *buttonRow = new QHBoxLayout;
    buttonRow->addWidget(addButton);
    buttonRow->addWidget(m_renameButton);
    buttonRow->addWidget(m_removeButton);
    buttonRow->addStretch();
    buttonRow->addWidget(TutorialUi::showMeButton(QStringLiteral("categories")));
    buttonRow->addWidget(closeButton);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(m_table);
    layout->addLayout(buttonRow);

    connect(addButton, &QPushButton::clicked, this, &CategoriesDialog::addCategory);
    connect(m_renameButton, &QPushButton::clicked, this, &CategoriesDialog::renameSelected);
    connect(m_removeButton, &QPushButton::clicked, this, &CategoriesDialog::removeSelected);
    connect(closeButton, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_table, &QTableWidget::cellDoubleClicked, this, &CategoriesDialog::renameSelected);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &CategoriesDialog::updateButtons);

    refresh();
}

void CategoriesDialog::refresh(int selectId)
{
    QString error;
    const QList<CategoryListItem> items = m_repository.allWithCounts(&error);
    if (!error.isEmpty())
        QMessageBox::warning(this, windowTitle(), error);

    m_table->setRowCount(0);
    m_table->setRowCount(int(items.size()));
    for (int row = 0; row < items.size(); ++row) {
        const CategoryListItem &item = items.at(row);
        auto *nameItem = new QTableWidgetItem(item.category.name);
        nameItem->setData(Qt::UserRole, item.category.id);
        m_table->setItem(row, ColName, nameItem);

        auto *countItem = new QTableWidgetItem(QString::number(item.materialCount));
        countItem->setTextAlignment(Qt::AlignCenter);
        m_table->setItem(row, ColCount, countItem);

        if (item.category.id == selectId)
            m_table->selectRow(row);
    }
    updateButtons();
}

Category CategoriesDialog::selectedCategory() const
{
    const QList<QTableWidgetItem *> selected = m_table->selectedItems();
    if (selected.isEmpty())
        return {};
    const QTableWidgetItem *item = m_table->item(selected.first()->row(), ColName);
    return {item->data(Qt::UserRole).toInt(), item->text()};
}

void CategoriesDialog::updateButtons()
{
    const bool hasSelection = selectedCategory().id > 0;
    m_renameButton->setEnabled(hasSelection);
    m_removeButton->setEnabled(hasSelection);
}

void CategoriesDialog::addCategory()
{
    // Цикъл: при грешка (напр. повторено име) питаме пак, а написаното
    // остава в полето.
    Category category;
    while (askName(this, QStringLiteral("Нова категория"), category.name)) {
        QString error;
        if (m_repository.insert(category, &error)) {
            refresh(category.id);
            return;
        }
        QMessageBox::warning(this, windowTitle(), error);
    }
}

void CategoriesDialog::renameSelected()
{
    Category category = selectedCategory();
    if (category.id == 0)
        return;
    while (askName(this, QStringLiteral("Преименуване на категория"), category.name)) {
        QString error;
        if (m_repository.update(category, &error)) {
            refresh(category.id);
            return;
        }
        QMessageBox::warning(this, windowTitle(), error);
    }
}

void CategoriesDialog::removeSelected()
{
    const Category category = selectedCategory();
    if (category.id == 0)
        return;
    if (QMessageBox::question(this, windowTitle(),
                              QStringLiteral("Да се изтрие ли категорията „%1“?").arg(category.name),
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;

    QString error;
    if (!m_repository.remove(category.id, &error)) {
        QMessageBox::warning(this, windowTitle(), error);
        return;
    }
    refresh();
}
