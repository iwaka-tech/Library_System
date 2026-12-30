#include "editiondialog.h"

#include "categoryrepository.h"
#include "editionrepository.h"
#include "editionsummary.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDate>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

EditionDialog::EditionDialog(const Edition &edition, QWidget *parent)
    : QDialog(parent)
    , m_edition(edition)
{
    setWindowTitle(edition.id == 0 ? QStringLiteral("Ново електронно издание")
                                   : QStringLiteral("Редакция на електронно издание"));
    setMinimumWidth(520);

    // Файлът се показва, но не се променя тук.
    auto *file = new QLabel(QStringLiteral("%1  (%2, %3)")
                                .arg(edition.fileName, EditionFormat::displayName(edition.format),
                                     EditionFormat::humanSize(edition.fileSize)));
    file->setTextInteractionFlags(Qt::TextSelectableByMouse);
    file->setWordWrap(true);

    m_title = new QLineEdit(edition.title);
    m_title->setMaxLength(300);
    m_author = new QLineEdit(edition.author);
    m_author->setMaxLength(300);
    m_author->setPlaceholderText(QStringLiteral("няколко автора - със запетая"));

    m_category = new QComboBox;
    m_category->addItem(QStringLiteral("(без категория)"), 0);
    for (const Category &c : CategoryRepository().all())
        m_category->addItem(c.name, c.id);
    m_category->setCurrentIndex(qMax(0, m_category->findData(edition.categoryId)));

    m_year = new QSpinBox;
    m_year->setRange(1449, QDate::currentDate().year()); // 1449 = "неизвестна"
    m_year->setSpecialValueText(QStringLiteral("—"));
    m_year->setValue(edition.year == 0 ? 1449 : edition.year);

    m_isbn = new QLineEdit(edition.isbn);
    m_isbn->setMaxLength(20);
    m_publisher = new QLineEdit(edition.publisher);
    m_publisher->setMaxLength(200);
    m_language = new QLineEdit(edition.language);
    m_language->setMaxLength(20);
    m_language->setPlaceholderText(QStringLiteral("напр. bg, en"));
    m_description = new QPlainTextEdit(edition.description);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Save)->setText(QStringLiteral("Запази"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отказ"));
    connect(buttons, &QDialogButtonBox::accepted, this, &EditionDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto *form = new QFormLayout(this);
    form->addRow(QStringLiteral("Файл:"), file);
    form->addRow(QStringLiteral("Заглавие*:"), m_title);
    form->addRow(QStringLiteral("Автор:"), m_author);
    form->addRow(QStringLiteral("Категория:"), m_category);
    form->addRow(QStringLiteral("Година:"), m_year);
    form->addRow(QStringLiteral("ISBN / ISSN:"), m_isbn);
    form->addRow(QStringLiteral("Издател:"), m_publisher);
    form->addRow(QStringLiteral("Език:"), m_language);
    form->addRow(QStringLiteral("Описание:"), m_description);
    // Резюмето го пише ИИ, но студентите го виждат от името на библиотеката.
    if (const auto summary = EditionSummaryRepository().find(edition.id)) {
        auto *text = new QPlainTextEdit(summary->text);
        text->setReadOnly(true);
        text->setTabChangesFocus(true);
        m_removeSummary = new QCheckBox(QStringLiteral("Изтрий го (при следващо поискване се прави ново)"));
        auto *box = new QVBoxLayout;
        box->addWidget(text);
        box->addWidget(m_removeSummary);
        form->addRow(QStringLiteral("Резюме от ИИ:"), box);
    }
    form->addRow(buttons);
}

bool EditionDialog::removeSummary() const
{
    return m_removeSummary && m_removeSummary->isChecked();
}

void EditionDialog::accept()
{
    Edition e = m_edition;
    e.title = m_title->text();
    e.author = m_author->text();
    e.categoryId = m_category->currentData().toInt();
    e.year = m_year->value() == m_year->minimum() ? 0 : m_year->value();
    e.isbn = m_isbn->text();
    e.publisher = m_publisher->text();
    e.language = m_language->text();
    e.description = m_description->toPlainText();
    QString error;
    if (!EditionRepository::validate(e, &error)) {
        QMessageBox::warning(this, windowTitle(), error);
        return; // прозорецът остава отворен - нищо въведено не се губи
    }
    m_edition = e;
    QDialog::accept();
}
