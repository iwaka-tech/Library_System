#include "materialstab.h"

#include "categoriesdialog.h"
#include "categoryrepository.h"
#include "materialdialog.h"

#include <QColor>
#include <QComboBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

namespace {

// Номерата на колоните в таблицата - с имена вместо "магически" числа.
enum Column {
    ColInventoryNo,
    ColType,
    ColTitle,
    ColAuthor,
    ColIsbn,
    ColCategory,
    ColYear,
    ColLocation,
    ColStatus,
    ColumnCount
};

QTableWidgetItem *makeItem(const QString &text)
{
    return new QTableWidgetItem(text);
}

} // namespace

MaterialsTab::MaterialsTab(bool readOnly, QWidget *parent)
    : QWidget(parent)
{
    // --- Ред с критерии за търсене ---
    m_searchEdit = new QLineEdit;
    m_searchEdit->setPlaceholderText(QStringLiteral("Търси по заглавие, автор, инв. № или ISBN…"));
    m_searchEdit->setClearButtonEnabled(true);

    m_categoryFilter = new QComboBox;
    reloadCategoryFilter();

    m_statusFilter = new QComboBox;
    m_statusFilter->addItem(QStringLiteral("Всички"), int(MaterialFilter::Status::Any));
    m_statusFilter->addItem(QStringLiteral("Свободни"), int(MaterialFilter::Status::Available));
    m_statusFilter->addItem(QStringLiteral("Заети"), int(MaterialFilter::Status::Borrowed));
    m_statusFilter->addItem(QStringLiteral("Отписани"), int(MaterialFilter::Status::WrittenOff));

    auto *searchRow = new QHBoxLayout;
    searchRow->addWidget(m_searchEdit, 1); // 1 = заема свободното място
    searchRow->addWidget(new QLabel(QStringLiteral("Категория:")));
    searchRow->addWidget(m_categoryFilter);
    searchRow->addWidget(new QLabel(QStringLiteral("Статус:")));
    searchRow->addWidget(m_statusFilter);

    // --- Таблицата ---
    m_table = new QTableWidget(0, ColumnCount);
    m_table->setHorizontalHeaderLabels({QStringLiteral("Инв. №"), QStringLiteral("Вид"),
                                        QStringLiteral("Заглавие"), QStringLiteral("Автор"),
                                        QStringLiteral("ISBN / ISSN"),
                                        QStringLiteral("Категория"), QStringLiteral("Година"),
                                        QStringLiteral("Местоположение"), QStringLiteral("Статус")});
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);   // избира се цял ред
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);    // редакция само през диалога
    m_table->verticalHeader()->hide();
    m_table->horizontalHeader()->setSectionResizeMode(ColTitle, QHeaderView::Stretch);
    m_table->setSortingEnabled(true); // подреждане с клик върху заглавие на колона

    // --- Бутони ---
    auto *addButton = new QPushButton(QStringLiteral("Добави"));
    m_editButton = new QPushButton(QStringLiteral("Редактирай"));
    m_deleteButton = new QPushButton(QStringLiteral("Изтрий"));
    m_deleteButton->setToolTip(QStringLiteral("Само за грешно въведени материали без история на заемания"));
    m_statusButton = new QPushButton(QStringLiteral("Отпиши / възстанови…"));
    m_statusButton->setToolTip(QStringLiteral("Отбелязва материала като изгубен или бракуван (или го връща в наличност)"));

    auto *categoriesButton = new QPushButton(QStringLiteral("Категории…"));
    categoriesButton->setToolTip(QStringLiteral("Добавяне, преименуване и изтриване на категории"));

    auto *buttonRow = new QHBoxLayout;
    buttonRow->addWidget(addButton);
    buttonRow->addWidget(m_editButton);
    buttonRow->addWidget(m_deleteButton);
    buttonRow->addWidget(m_statusButton);
    buttonRow->addStretch();
    buttonRow->addWidget(categoriesButton);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(searchRow);
    layout->addWidget(m_table);
    layout->addLayout(buttonRow);

    // --- Връзки сигнал -> слот ---
    // Търсенето става веднага при писане/смяна на филтър - без бутон "Търси".
    connect(m_searchEdit, &QLineEdit::textChanged, this, &MaterialsTab::refresh);
    connect(m_categoryFilter, &QComboBox::currentIndexChanged, this, &MaterialsTab::refresh);
    connect(m_statusFilter, &QComboBox::currentIndexChanged, this, &MaterialsTab::refresh);

    connect(addButton, &QPushButton::clicked, this, &MaterialsTab::addMaterial);
    connect(m_editButton, &QPushButton::clicked, this, &MaterialsTab::editSelected);
    connect(m_deleteButton, &QPushButton::clicked, this, &MaterialsTab::deleteSelected);
    connect(m_statusButton, &QPushButton::clicked, this, &MaterialsTab::changeStatusOfSelected);
    connect(categoriesButton, &QPushButton::clicked, this, &MaterialsTab::manageCategories);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &MaterialsTab::updateButtons);

    if (readOnly) {
        // Читателят само разглежда: скриваме бутоните, а двойното щракване
        // не отваря редакцията. (Скрит бутон не може да бъде натиснат.)
        for (QPushButton *button : {addButton, m_editButton, m_deleteButton, m_statusButton, categoriesButton})
            button->hide();
    } else {
        connect(m_table, &QTableWidget::cellDoubleClicked, this, &MaterialsTab::editSelected);
    }

    refresh();
}

void MaterialsTab::reloadCategoryFilter()
{
    const int selectedId = m_categoryFilter->currentData().toInt();
    m_categoryFilter->blockSignals(true); // да не се вика refresh() за всеки добавен ред
    m_categoryFilter->clear();
    m_categoryFilter->addItem(QStringLiteral("Всички"), 0);
    for (const Category &category : CategoryRepository().all())
        m_categoryFilter->addItem(category.name, category.id);
    const int index = m_categoryFilter->findData(selectedId);
    m_categoryFilter->setCurrentIndex(index >= 0 ? index : 0);
    m_categoryFilter->blockSignals(false);
}

void MaterialsTab::manageCategories()
{
    CategoriesDialog(this).exec();
    // Имената може да са сменени - обновяваме и филтъра, и списъка.
    reloadCategoryFilter();
    refresh();
}

void MaterialsTab::refresh()
{
    MaterialFilter filter;
    filter.text = m_searchEdit->text();
    filter.categoryId = m_categoryFilter->currentData().toInt();
    filter.status = MaterialFilter::Status(m_statusFilter->currentData().toInt());

    QString error;
    const QList<MaterialListItem> items = m_repository.search(filter, &error);
    if (!error.isEmpty())
        QMessageBox::warning(this, QStringLiteral("Грешка при търсене"), error);

    // Докато пълним таблицата, подреждането трябва да е изключено -
    // иначе редовете се разместват по време на попълването.
    m_table->setSortingEnabled(false);
    m_table->setRowCount(0);
    m_table->setRowCount(items.size());

    for (int row = 0; row < items.size(); ++row) {
        const MaterialListItem &item = items.at(row);
        const Material &m = item.material;

        auto *inventoryItem = makeItem(m.inventoryNo);
        inventoryItem->setData(Qt::UserRole, m.id); // скрито пазим id на материала
        m_table->setItem(row, ColInventoryNo, inventoryItem);
        m_table->setItem(row, ColType, makeItem(MaterialType::displayName(m.type)));
        m_table->setItem(row, ColTitle, makeItem(m.title));
        m_table->setItem(row, ColAuthor, makeItem(m.author));
        m_table->setItem(row, ColIsbn, makeItem(m.isbn));
        m_table->setItem(row, ColCategory, makeItem(item.categoryName));

        // Годината като число (а не текст), за да се подрежда числово.
        auto *yearItem = new QTableWidgetItem;
        if (m.year > 0)
            yearItem->setData(Qt::DisplayRole, m.year);
        m_table->setItem(row, ColYear, yearItem);

        m_table->setItem(row, ColLocation, makeItem(m.location));

        // Статусът за екрана съчетава две неща: физическото състояние
        // (materials.status) и дали в момента е у читател (от loans).
        QString statusText;
        QColor statusColor;
        if (m.status != MaterialStatus::Active) {
            statusText = MaterialStatus::displayName(m.status); // "Изгубен" / "Бракуван"
            statusColor = QColor(0x75, 0x75, 0x75);              // сиво
        } else if (item.borrowed) {
            statusText = QStringLiteral("Зает");
            statusColor = QColor(0xB0, 0x30, 0x30);              // червено
        } else {
            statusText = QStringLiteral("Свободен");
            statusColor = QColor(0x2E, 0x7D, 0x32);              // зелено
        }
        auto *statusItem = makeItem(statusText);
        statusItem->setForeground(statusColor);
        m_table->setItem(row, ColStatus, statusItem);
    }

    m_table->setSortingEnabled(true);
    m_table->resizeColumnsToContents();
    m_table->horizontalHeader()->setSectionResizeMode(ColTitle, QHeaderView::Stretch);
    updateButtons();
}

int MaterialsTab::selectedMaterialId() const
{
    const QList<QTableWidgetItem *> selected = m_table->selectedItems();
    if (selected.isEmpty())
        return 0;
    const int row = selected.first()->row();
    return m_table->item(row, ColInventoryNo)->data(Qt::UserRole).toInt();
}

void MaterialsTab::updateButtons()
{
    // Без избран ред бутоните са неактивни - няма как да се натиснат по грешка.
    const bool hasSelection = selectedMaterialId() != 0;
    m_editButton->setEnabled(hasSelection);
    m_deleteButton->setEnabled(hasSelection);
    m_statusButton->setEnabled(hasSelection);
}

void MaterialsTab::addMaterial()
{
    Material material;
    material.type = MaterialType::Book;
    MaterialDialog dialog(material, this);
    if (dialog.exec() == QDialog::Accepted) // exec() чака, докато диалогът се затвори
        refresh();
}

void MaterialsTab::editSelected()
{
    const std::optional<Material> material = m_repository.findById(selectedMaterialId());
    if (!material) {
        refresh(); // материалът е изтрит междувременно
        return;
    }
    MaterialDialog dialog(*material, this);
    if (dialog.exec() == QDialog::Accepted)
        refresh();
}

void MaterialsTab::deleteSelected()
{
    const std::optional<Material> material = m_repository.findById(selectedMaterialId());
    if (!material)
        return;

    // Потвърждение - изтриването не може да се отмени.
    const auto answer = QMessageBox::question(
        this, QStringLiteral("Изтриване"),
        QStringLiteral("Да бъде ли изтрит материалът „%1“ (инв. № %2)?")
            .arg(material->title, material->inventoryNo));
    if (answer != QMessageBox::Yes)
        return;

    QString error;
    if (!m_repository.remove(material->id, &error))
        QMessageBox::warning(this, QStringLiteral("Материалът не е изтрит"), error);
    refresh();
}

void MaterialsTab::changeStatusOfSelected()
{
    const std::optional<Material> material = m_repository.findById(selectedMaterialId());
    if (!material)
        return;

    // Списък за избор: "В наличност", "Изгубен", "Бракуван"; текущият е избран.
    const QStringList codes = MaterialStatus::allCodes();
    QStringList names;
    for (const QString &code : codes)
        names << MaterialStatus::displayName(code);

    bool ok = false;
    const QString chosenName = QInputDialog::getItem(
        this, QStringLiteral("Статус на материала"),
        QStringLiteral("„%1“ (инв. № %2):").arg(material->title, material->inventoryNo),
        names, codes.indexOf(material->status), false /* не може да се пише свободен текст */, &ok);
    if (!ok)
        return; // натиснат е "Cancel"

    const QString chosenCode = codes.at(names.indexOf(chosenName));
    if (chosenCode == material->status)
        return;

    QString error;
    if (!m_repository.setStatus(material->id, chosenCode, &error))
        QMessageBox::warning(this, QStringLiteral("Статусът не е променен"), error);
    refresh();
}
