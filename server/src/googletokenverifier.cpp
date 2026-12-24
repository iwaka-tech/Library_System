#include "googletokenverifier.h"

#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrlQuery>

GoogleTokenVerifier::GoogleTokenVerifier(const HttpFetcher &fetcher, QString clientId, QString domain,
                                         QUrl tokenInfoUrl)
    : m_fetcher(fetcher)
    , m_clientId(std::move(clientId))
    , m_domain(std::move(domain))
    , m_tokenInfoUrl(std::move(tokenInfoUrl))
{
}

std::optional<GoogleUser> GoogleTokenVerifier::verify(const QByteArray &idToken, QString *errorMessage,
                                                      int timeoutMs) const
{
    auto fail = [&](const QString &text) {
        if (errorMessage)
            *errorMessage = text;
        return std::nullopt;
    };
    if (m_clientId.isEmpty())
        return fail(QStringLiteral("Входът с Google не е настроен на сървъра."));
    if (idToken.isEmpty() || idToken.size() > 8192)
        return fail(QStringLiteral("Невалиден токен."));

    // 1) Google проверява подписа и срока: 200 = токенът е истински.
    QUrl url = m_tokenInfoUrl;
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("id_token"), QString::fromLatin1(idToken));
    url.setQuery(query);
    const HttpFetcher::Result reply = m_fetcher.get(url, timeoutMs);
    if (reply.status == 0)
        return fail(QStringLiteral("Google не отговаря. Опитайте отново."));
    if (reply.status != 200)
        return fail(QStringLiteral("Google не потвърди входа."));
    const QJsonObject info = QJsonDocument::fromJson(reply.body).object();
    if (info.value(QStringLiteral("aud")).toString() != m_clientId)
        return fail(QStringLiteral("Токенът е издаден за друго приложение."));

    // 2) Нашите проверки на съдържанието (същите като в настолната програма).
    GoogleOAuthConfig config;
    config.clientId = m_clientId;
    config.allowedDomain = m_domain;
    return GoogleAuth::userFromIdToken(idToken, config, QDateTime::currentSecsSinceEpoch(), errorMessage);
}
