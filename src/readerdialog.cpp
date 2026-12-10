#include "readerdialog.h"

#include <QDateEdit>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

ReaderDialog::ReaderDialog(const Reader &reader, QWidget *parent)
    : QDialog(parent)
    , m_reader(reader)
{
    const bool isNew = reader.id == 0;
    setWindowTitle(isNew ? QStringLiteral("Нов читател") : QStringLiteral("Редакция на читател"));
    setMinimumWidth(420);

    // За нов читател предлагаме следващия свободен номер - библиотекарят
    // може да го смени (напр. ако картата вече е отпечатана с друг номер).
    m_readerNoEdit = new QLineEdit(isNew ? m_repository.suggestReaderNo() : reader.readerNo);
    m_readerNoEdit->setMaxLength(30);

    m_firstNameEdit = new QLineEdit(reader.firstName);
    m_firstNameEdit->setMaxLength(60);
    m_lastNameEdit = new QLineEdit(reader.lastName);
    m_lastNameEdit->setMaxLength(60);

    m_phoneEdit = new QLineEdit(reader.phone);
    m_phoneEdit->setMaxLength(25);
    m_phoneEdit->setPlaceholderText(QStringLiteral("напр. 0888 123 456"));

    m_emailEdit = new QLineEdit(reader.email);
    m_emailEdit->setMaxLength(100);
    m_emailEdit->setPlaceholderText(QStringLiteral("напр. ivan@example.com"));

    // Дата с календар: не може да се въведе несъществуваща дата
    // (напр. 31.02), а максимумът е днес - не може и бъдеща.
    m_registeredOnEdit = new QDateEdit(reader.registeredOn.isValid() ? reader.registeredOn
                                                                     : QDate::currentDate());
    m_registeredOnEdit->setCalendarPopup(true);
    m_registeredOnEdit->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));
    m_registeredOnEdit->setMaximumDate(QDate::currentDate());

    auto *form = new QFormLayout;
    form->addRow(QStringLiteral("Читателски номер *"), m_readerNoEdit);
    form->addRow(QStringLiteral("Име *"), m_firstNameEdit);
    form->addRow(QStringLiteral("Фамилия *"), m_lastNameEdit);
    form->addRow(QStringLiteral("Телефон"), m_phoneEdit);
    form->addRow(QStringLiteral("Имейл"), m_emailEdit);
    form->addRow(QStringLiteral("Регистриран на"), m_registeredOnEdit);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Save)->setText(QStringLiteral("Запази"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отказ"));
    connect(buttons, &QDialogButtonBox::accepted, this, &ReaderDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &ReaderDialog::reject);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addWidget(buttons);

    // При нов читател курсорът е директно в полето за име.
    if (isNew)
        m_firstNameEdit->setFocus();
}

Reader ReaderDialog::readerFromFields() const
{
    Reader r = m_reader; // запазва id
    r.readerNo = m_readerNoEdit->text().trimmed();
    r.firstName = m_firstNameEdit->text().trimmed();
    r.lastName = m_lastNameEdit->text().trimmed();
    r.phone = m_phoneEdit->text().trimmed();
    r.email = m_emailEdit->text().trimmed();
    r.registeredOn = m_registeredOnEdit->date();
    return r;
}

void ReaderDialog::accept()
{
    Reader reader = readerFromFields();
    QString error;
    const bool ok = reader.id == 0 ? m_repository.insert(reader, &error)
                                   : m_repository.update(reader, &error);
    if (!ok) {
        QMessageBox::warning(this, QStringLiteral("Читателят не е записан"), error);
        return;
    }
    m_reader = reader;
    QDialog::accept();
}
