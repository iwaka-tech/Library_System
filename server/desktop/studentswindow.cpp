#include "studentswindow.h"

#include <QDesktopServices>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

#include <utility>

StudentsWindow::StudentsWindow(QUrl address, bool trialLogin, QWidget *parent)
    : QWidget(parent)
    , m_address(std::move(address))
{
    setWindowTitle(QStringLiteral("Студентско приложение"));

    auto *title = new QLabel(QStringLiteral("Студентското приложение работи"));
    QFont large = title->font();
    large.setPointSizeF(large.pointSizeF() * 1.5);
    large.setBold(true);
    title->setFont(large);

    const QString shown = m_address.toString(QUrl::StripTrailingSlash);
    auto *link = new QLabel(QStringLiteral("<a href=\"%1\">%1</a>").arg(shown));
    link->setTextInteractionFlags(Qt::TextBrowserInteraction);
    connect(link, &QLabel::linkActivated, this, &StudentsWindow::openInBrowser);

    QString text = QStringLiteral("Отваря се в браузъра, само на този компютър.\n"
                                  "Спира, когато затворите този прозорец.");
    if (trialLogin)
        text += QStringLiteral("\n\nВходът е пробен: с имейл @trakia-uni.bg, без парола.");

    auto *open = new QPushButton(QStringLiteral("Отвори в браузъра"));
    open->setDefault(true);
    connect(open, &QPushButton::clicked, this, &StudentsWindow::openInBrowser);
    auto *stop = new QPushButton(QStringLiteral("Спри"));
    connect(stop, &QPushButton::clicked, this, &QWidget::close);

    auto *buttons = new QHBoxLayout;
    buttons->addWidget(open);
    buttons->addWidget(stop);
    buttons->addStretch();

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 20, 24, 20);
    layout->setSpacing(10);
    layout->addWidget(title);
    layout->addWidget(link);
    layout->addWidget(new QLabel(text));
    layout->addSpacing(6);
    layout->addLayout(buttons);
    layout->setSizeConstraint(QLayout::SetFixedSize); // точно колкото е текстът
}

void StudentsWindow::openInBrowser()
{
    if (!QDesktopServices::openUrl(m_address))
        QMessageBox::warning(this, windowTitle(),
                             QStringLiteral("Браузърът не може да бъде отворен. Напишете адреса в него:\n%1").arg(m_address.toString()));
}
