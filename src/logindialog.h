#pragma once

#include "accessrepository.h"
#include "googlesignin.h"

#include <QDialog>

#include <optional>

class QLabel;
class QPushButton;

// Прозорецът за вход при стартиране.
class LoginDialog : public QDialog
{
    Q_OBJECT

public:
    explicit LoginDialog(QWidget *parent = nullptr);

    UserSession session() const { return m_session; }
    // Домейнът от настройките (или подразбиращият се) - за прозореца "Библиотекари".
    QString domain() const;

private:
    void signIn();
    void onSignedIn(const GoogleUser &user);
    void onFailed(const QString &message);
    void continueLocally();

    std::optional<GoogleOAuthConfig> m_config;
    GoogleSignIn *m_signIn = nullptr;
    UserSession m_session;
    QLabel *m_status = nullptr;
    QPushButton *m_googleButton = nullptr;
};
