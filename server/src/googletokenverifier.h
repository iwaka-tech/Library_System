#pragma once

// Проверка на Google id_token, получен от браузъра (Google Identity Services).
//
// За разлика от настолната програма, тук токенът идва от браузъра - а той
// може да бъде подправен. Затова подписът се проверява от самия Google
// (адресът tokeninfo), а после GoogleAuth::userFromIdToken проверява кой е
// издал токена, за кое приложение е, дали не е изтекъл и дали акаунтът е
// от домейна на университета.

#include "googlesignin.h"
#include "httpfetcher.h"

#include <QUrl>

#include <optional>

class GoogleTokenVerifier
{
public:
    GoogleTokenVerifier(const HttpFetcher &fetcher, QString clientId, QString domain,
                        QUrl tokenInfoUrl = QUrl(QStringLiteral("https://oauth2.googleapis.com/tokeninfo")));

    // Блокира, докато Google отговори (най-много timeoutMs). Самата заявка
    // се води от мрежовата нишка (HttpFetcher).
    std::optional<GoogleUser> verify(const QByteArray &idToken, QString *errorMessage, int timeoutMs = 10000) const;

private:
    const HttpFetcher &m_fetcher;
    QString m_clientId;
    QString m_domain;
    QUrl m_tokenInfoUrl;
};
