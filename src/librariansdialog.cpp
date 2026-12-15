#include "librariansdialog.h"

#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

LibrariansDialog::LibrariansDialog(const QString &currentEmail, const QString &domain, QWidget *parent)
    : QDialog(parent)
    , m_currentEmail(currentEmail)
    , m_domain(domain)
{
    setWindowTitle(QStringLiteral("Библиотекари"));
    resize(420, 340);

    auto *info = new QLabel(QStringLiteral(
        "Тези потребители имат пълен достъп. Всички останали с имейл @%1 влизат като читатели.").arg(domain));
    info->setWordWrap(true);
    m_list = new QListWidget;
    auto *addButton = new QPushButton(QStringLiteral("Добави…"));
    m_removeButton = new QPushButton(QStringLiteral("Премахни"));
    auto *closeButton = new QPushButton(QStringLiteral("Затвори"));
    for (QPushButton *button : {addButton, m_removeButton, closeButton})
        button->setAutoDefault(false);

    auto *buttons = new QHBoxLayout;
    buttons->addWidget(addButton);
    buttons->addWidget(m_removeButton);
    buttons->addStretch();
    buttons->addWidget(closeButton);
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(info);
    layout->addWidget(m_list, 1);
    layout->addLayout(buttons);

    connect(addButton, &QPushButton::clicked, this, &LibrariansDialog::addLibrarian);
    connect(m_removeButton, &QPushButton::clicked, this, &LibrariansDialog::removeSelected);
    connect(closeButton, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_list, &QListWidget::currentRowChanged, this, [this](int row) {
        m_removeButton->setEnabled(row >= 0);
    });
    refresh();
}

void LibrariansDialog::refresh()
{
    m_list->clear();
    for (const QString &email : m_repository.librarians()) {
        auto *item = new QListWidgetItem(email);
        if (email.compare(m_currentEmail, Qt::CaseInsensitive) == 0)
            item->setText(email + QStringLiteral("  (вие)"));
        item->setData(Qt::UserRole, email);
        m_list->addItem(item);
    }
    m_removeButton->setEnabled(false);
}

void LibrariansDialog::addLibrarian()
{
    QString email;
    while (true) {
        bool ok = false;
        email = QInputDialog::getText(this, windowTitle(),
                                      QStringLiteral("Университетски имейл (име@%1):").arg(m_domain),
                                      QLineEdit::Normal, email, &ok);
        if (!ok)
            return;
        QString error;
        if (m_repository.addLibrarian(email, m_domain, &error)) {
            refresh();
            return;
        }
        QMessageBox::warning(this, windowTitle(), error);
    }
}

void LibrariansDialog::removeSelected()
{
    const QListWidgetItem *item = m_list->currentItem();
    if (!item)
        return;
    const QString email = item->data(Qt::UserRole).toString();
    if (QMessageBox::question(this, windowTitle(),
                              QStringLiteral("Да се премахнат ли правата на библиотекар на %1?\n"
                                             "Той ще може да влиза само като читател.").arg(email),
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    QString error;
    if (!m_repository.removeLibrarian(email, m_currentEmail, &error))
        QMessageBox::warning(this, windowTitle(), error);
    refresh();
}
