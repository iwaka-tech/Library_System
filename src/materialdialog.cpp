#include "materialdialog.h"

#include "categoryrepository.h"

#include <QComboBox>
#include <QDate>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

MaterialDialog::MaterialDialog(const Material &material, QWidget *parent)
    : QDialog(parent)
    , m_material(material)
{
    setWindowTitle(material.id == 0 ? QStringLiteral("Нов материал")
                                    : QStringLiteral("Редакция на материал"));
    setMinimumWidth(450);

    // --- Полетата ---
    m_inventoryNoEdit = new QLineEdit(material.inventoryNo);
    m_inventoryNoEdit->setMaxLength(30);
    m_inventoryNoEdit->setPlaceholderText(QStringLiteral("напр. INV-00125"));

    // Падащо меню: показва "Книга", а пази кода "book" като data.
    m_typeCombo = new QComboBox;
    for (const QString &code : MaterialType::allCodes())
        m_typeCombo->addItem(MaterialType::displayName(code), code);
    const int typeIndex = m_typeCombo->findData(material.type);
    m_typeCombo->setCurrentIndex(typeIndex >= 0 ? typeIndex : 0);

    m_titleEdit = new QLineEdit(material.title);
    m_titleEdit->setMaxLength(200);

    m_authorEdit = new QLineEdit(material.author);
    m_authorEdit->setMaxLength(150);

    m_isbnEdit = new QLineEdit(material.isbn);
    m_isbnEdit->setMaxLength(20);
    m_isbnEdit->setPlaceholderText(QStringLiteral("ISBN или ISSN, с или без тирета"));

    // Категорията се избира от списък, а не се пише - няма правописни грешки.
    m_categoryCombo = new QComboBox;
    m_categoryCombo->addItem(QStringLiteral("(без категория)"), 0);
    for (const Category &category : CategoryRepository().all())
        m_categoryCombo->addItem(category.name, category.id);
    const int categoryIndex = m_categoryCombo->findData(material.categoryId);
    m_categoryCombo->setCurrentIndex(categoryIndex >= 0 ? categoryIndex : 0);

    // Годината е число в граници - не може да се въведе текст или бъдеща
    // година. Най-малката стойност (0) се показва като "—" = неизвестна.
    m_yearSpin = new QSpinBox;
    m_yearSpin->setRange(0, QDate::currentDate().year());
    m_yearSpin->setSpecialValueText(QStringLiteral("—"));
    m_yearSpin->setValue(material.year);

    m_locationEdit = new QLineEdit(material.location);
    m_locationEdit->setMaxLength(100);
    m_locationEdit->setPlaceholderText(QStringLiteral("напр. Зала 2, рафт Б-4"));

    auto *form = new QFormLayout;
    form->addRow(QStringLiteral("Инвентарен номер *"), m_inventoryNoEdit);
    form->addRow(QStringLiteral("Вид *"), m_typeCombo);
    form->addRow(QStringLiteral("Заглавие *"), m_titleEdit);
    form->addRow(QStringLiteral("Автор"), m_authorEdit);
    form->addRow(QStringLiteral("ISBN / ISSN"), m_isbnEdit);
    form->addRow(QStringLiteral("Категория"), m_categoryCombo);
    form->addRow(QStringLiteral("Година"), m_yearSpin);
    form->addRow(QStringLiteral("Местоположение"), m_locationEdit);

    // --- Бутоните ---
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Save)->setText(QStringLiteral("Запази"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отказ"));
    // Сигнал -> слот: при натискане на бутона Qt извиква съответния метод.
    connect(buttons, &QDialogButtonBox::accepted, this, &MaterialDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &MaterialDialog::reject);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addWidget(buttons);
}

Material MaterialDialog::materialFromFields() const
{
    Material m = m_material; // запазва id
    m.inventoryNo = m_inventoryNoEdit->text().trimmed();
    m.type = m_typeCombo->currentData().toString();
    m.title = m_titleEdit->text().trimmed();
    m.author = m_authorEdit->text().trimmed();
    m.isbn = m_isbnEdit->text().trimmed();
    m.categoryId = m_categoryCombo->currentData().toInt();
    m.year = m_yearSpin->value();
    m.location = m_locationEdit->text().trimmed();
    return m;
}

void MaterialDialog::accept()
{
    Material material = materialFromFields();

    // insert()/update() сами извикват validate() и проверяват за
    // повтарящ се инвентарен номер.
    QString error;
    const bool ok = material.id == 0 ? m_repository.insert(material, &error)
                                     : m_repository.update(material, &error);
    if (!ok) {
        QMessageBox::warning(this, QStringLiteral("Материалът не е записан"), error);
        return; // прозорецът остава отворен - потребителят може да поправи грешката
    }

    m_material = material;
    QDialog::accept(); // затваря прозореца с резултат "Accepted"
}
