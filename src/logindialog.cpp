#include "logindialog.h"

#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

LoginDialog::LoginDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Вход - Библиотечна информационна система"));
    setMinimumWidth(460);

    QString configError;
    m_config = GoogleOAuthConfig::load(GoogleOAuthConfig::defaultFilePath(), &configError);

    auto *title = new QLabel(QStringLiteral("Библиотечна информационна система"));
    QFont font = title->font();
    font.setPointSizeF(font.pointSizeF() * 1.5);
    font.setBold(true);
    title->setFont(font);
    title->setAlignment(Qt::AlignCenter);

    auto *hint = new QLabel(QStringLiteral("Влезте с университетския си акаунт в Google (@%1).").arg(domain()));
    hint->setAlignment(Qt::AlignCenter);
    hint->setWordWrap(true);

    m_googleButton = new QPushButton(QStringLiteral("Вход с Google"));
    m_googleButton->setMinimumHeight(40);
    m_status = new QLabel;
    m_status->setWordWrap(true);
    m_status->setAlignment(Qt::AlignCenter);
    auto *closeButton = new QPushButton(QStringLiteral("Изход"));
    closeButton->setAutoDefault(false);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(title);
    layout->addWidget(hint);
    layout->addSpacing(12);
    layout->addWidget(m_googleButton);
    layout->addWidget(m_status);

    connect(m_googleButton, &QPushButton::clicked, this, &LoginDialog::signIn);
    connect(closeButton, &QPushButton::clicked, this, &QDialog::reject);

    if (!m_config) {
        // Без настройки вход с Google е невъзможен. За да може програмата
        // да се пробва (напр. от преподавателя) без Google Cloud проект,
        // има локален режим. Той се появява САМО когато файлът липсва -
        // щом Google вход е настроен, няма как да се влезе без него.
        m_googleButton->setEnabled(false);
        m_status->setText(QStringLiteral("Входът с Google не е настроен (вж. docs/google-login.md).\n%1")
                              .arg(configError));
        auto *localButton = new QPushButton(QStringLiteral("Продължи без вход (локален режим, библиотекар)"));
        localButton->setAutoDefault(false);
        layout->addWidget(localButton);
        connect(localButton, &QPushButton::clicked, this, &LoginDialog::continueLocally);
    }
    layout->addWidget(closeButton, 0, Qt::AlignRight);
}

QString LoginDialog::domain() const
{
    return m_config ? m_config->allowedDomain : GoogleOAuthConfig().allowedDomain;
}

void LoginDialog::signIn()
{
    if (m_signIn) {
        // Втори клик = нов опит (напр. потребителят е затворил браузъра).
        m_signIn->disconnect(this);
        m_signIn->cancel();
        m_signIn->deleteLater();
    }
    m_signIn = new GoogleSignIn(*m_config, this);
    connect(m_signIn, &GoogleSignIn::succeeded, this, &LoginDialog::onSignedIn);
    connect(m_signIn, &GoogleSignIn::failed, this, &LoginDialog::onFailed);
    m_status->setText(QStringLiteral("Отворихме браузъра. Влезте там и се върнете тук.\n"
                                     "(Ако нищо не се случи, натиснете бутона отново.)"));
    m_signIn->start();
}

void LoginDialog::onSignedIn(const GoogleUser &user)
{
    QString error;
    const auto session = AccessRepository().sessionFor(user.email, user.name, &error);
    if (!session) {
        onFailed(error);
        return;
    }
    m_session = *session;
    if (m_session.firstLibrarian)
        QMessageBox::information(this, windowTitle(),
                                 QStringLiteral("Това е първият вход в системата.\n"
                                                "%1 е записан като библиотекар. Други библиотекари се добавят от\n"
                                                "менюто „Акаунт“ → „Библиотекари…“.").arg(m_session.email));
    accept();
}

void LoginDialog::onFailed(const QString &message)
{
    m_status->setText(message);
    // Прозорецът може да е зад браузъра - изваждаме го отпред.
    raise();
    activateWindow();
}

void LoginDialog::continueLocally()
{
    m_session = UserSession();
    m_session.role = UserRole::Librarian;
    accept();
}
