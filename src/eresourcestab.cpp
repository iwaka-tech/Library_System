#include "eresourcestab.h"

#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSplitter>
#include <QTextBrowser>
#include <QUrl>
#include <QVBoxLayout>

namespace {

// Малък прозорец за добавяне/редакция. Връща false при "Отказ".
bool editResource(QWidget *parent, const QString &title, EResource &resource)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(title);
    dialog.resize(560, 420);
    auto *name = new QLineEdit(resource.name);
    auto *url = new QLineEdit(resource.url);
    url->setPlaceholderText(QStringLiteral("https://…"));
    auto *description = new QPlainTextEdit(resource.description);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Save)->setText(QStringLiteral("Запази"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отказ"));

    auto *form = new QFormLayout(&dialog);
    form->addRow(QStringLiteral("Име*:"), name);
    form->addRow(QStringLiteral("Адрес*:"), url);
    form->addRow(QStringLiteral("Описание:"), description);
    form->addRow(buttons);

    // Проверяваме преди затваряне - при грешка прозорецът остава отворен.
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        const EResource candidate{resource.id, name->text(), url->text(), description->toPlainText()};
        QString error;
        if (!EResourceRepository::validate(candidate, &error)) {
            QMessageBox::warning(&dialog, title, error);
            return;
        }
        resource = candidate;
        dialog.accept();
    });
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    return dialog.exec() == QDialog::Accepted;
}

} // namespace

EResourcesTab::EResourcesTab(bool canEdit, QWidget *parent)
    : QWidget(parent)
{
    m_list = new QListWidget;

    m_title = new QLabel;
    QFont titleFont = m_title->font();
    titleFont.setPointSizeF(titleFont.pointSizeF() * 1.4);
    titleFont.setBold(true);
    m_title->setFont(titleFont);
    m_url = new QLabel;
    m_url->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_description = new QTextBrowser;
    m_openButton = new QPushButton(QStringLiteral("Отвори сайта в браузъра"));

    auto *details = new QWidget;
    auto *detailsLayout = new QVBoxLayout(details);
    detailsLayout->setContentsMargins(0, 0, 0, 0);
    detailsLayout->addWidget(m_title);
    detailsLayout->addWidget(m_url);
    detailsLayout->addWidget(m_description, 1);
    auto *openRow = new QHBoxLayout;
    openRow->addWidget(m_openButton);
    openRow->addStretch();
    detailsLayout->addLayout(openRow);

    auto *splitter = new QSplitter;
    splitter->addWidget(m_list);
    splitter->addWidget(details);
    splitter->setStretchFactor(1, 3);
    splitter->setSizes({250, 750});

    auto *note = new QLabel(QStringLiteral(
        "Достъпът до базите данни е от мрежата на университета или с университетски акаунт."));
    note->setWordWrap(true);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(note);
    layout->addWidget(splitter, 1);

    if (canEdit) {
        auto *addButton = new QPushButton(QStringLiteral("Добави…"));
        m_editButton = new QPushButton(QStringLiteral("Редактирай…"));
        m_deleteButton = new QPushButton(QStringLiteral("Изтрий"));
        auto *buttonRow = new QHBoxLayout;
        buttonRow->addWidget(addButton);
        buttonRow->addWidget(m_editButton);
        buttonRow->addWidget(m_deleteButton);
        buttonRow->addStretch();
        layout->addLayout(buttonRow);
        connect(addButton, &QPushButton::clicked, this, &EResourcesTab::addResource);
        connect(m_editButton, &QPushButton::clicked, this, &EResourcesTab::editSelected);
        connect(m_deleteButton, &QPushButton::clicked, this, &EResourcesTab::deleteSelected);
    }

    connect(m_list, &QListWidget::currentRowChanged, this, &EResourcesTab::showSelected);
    connect(m_list, &QListWidget::itemDoubleClicked, this, &EResourcesTab::openSelected);
    connect(m_openButton, &QPushButton::clicked, this, &EResourcesTab::openSelected);

    refresh();
}

void EResourcesTab::refresh()
{
    const int keepId = selected().id;
    QString error;
    m_resources = m_repository.all(&error);
    if (!error.isEmpty())
        QMessageBox::warning(this, QStringLiteral("Бази данни"), error);

    m_list->blockSignals(true);
    m_list->clear();
    int row = m_resources.isEmpty() ? -1 : 0;
    for (int i = 0; i < m_resources.size(); ++i) {
        m_list->addItem(m_resources.at(i).name);
        if (m_resources.at(i).id == keepId)
            row = i;
    }
    m_list->setCurrentRow(row);
    m_list->blockSignals(false);
    showSelected();
}

EResource EResourcesTab::selected() const
{
    const int row = m_list ? m_list->currentRow() : -1;
    return row >= 0 && row < m_resources.size() ? m_resources.at(row) : EResource{};
}

void EResourcesTab::showSelected()
{
    const EResource resource = selected();
    m_title->setText(resource.name);
    m_url->setText(resource.url);
    // setPlainText, а не setHtml: описанието е въведено от потребител и
    // не трябва да се тълкува като HTML (напр. скрити връзки).
    m_description->setPlainText(resource.description);
    const bool has = resource.id > 0;
    m_openButton->setEnabled(has);
    if (m_editButton) {
        m_editButton->setEnabled(has);
        m_deleteButton->setEnabled(has);
    }
}

void EResourcesTab::openSelected()
{
    const EResource resource = selected();
    // Проверяваме отново (https) точно преди отваряне.
    QString error;
    if (resource.id == 0 || !EResourceRepository::validate(resource, &error)) {
        if (!error.isEmpty())
            QMessageBox::warning(this, QStringLiteral("Бази данни"), error);
        return;
    }
    if (!QDesktopServices::openUrl(QUrl(resource.url)))
        QMessageBox::warning(this, QStringLiteral("Бази данни"), QStringLiteral("Браузърът не може да бъде отворен."));
}

void EResourcesTab::addResource()
{
    EResource resource;
    while (editResource(this, QStringLiteral("Нов ресурс"), resource)) {
        QString error;
        if (m_repository.insert(resource, &error)) {
            refresh();
            for (int i = 0; i < m_resources.size(); ++i)
                if (m_resources.at(i).id == resource.id)
                    m_list->setCurrentRow(i);
            return;
        }
        QMessageBox::warning(this, QStringLiteral("Нов ресурс"), error);
    }
}

void EResourcesTab::editSelected()
{
    EResource resource = selected();
    if (resource.id == 0)
        return;
    while (editResource(this, QStringLiteral("Редакция на ресурс"), resource)) {
        QString error;
        if (m_repository.update(resource, &error)) {
            refresh();
            return;
        }
        QMessageBox::warning(this, QStringLiteral("Редакция на ресурс"), error);
    }
}

void EResourcesTab::deleteSelected()
{
    const EResource resource = selected();
    if (resource.id == 0)
        return;
    if (QMessageBox::question(this, QStringLiteral("Бази данни"),
                              QStringLiteral("Да се изтрие ли „%1“ от списъка?").arg(resource.name),
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    QString error;
    if (!m_repository.remove(resource.id, &error))
        QMessageBox::warning(this, QStringLiteral("Бази данни"), error);
    refresh();
}
