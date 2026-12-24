#include "literaturesource.h"

#include <QRegularExpression>

QJsonObject FoundWork::toJson() const
{
    constexpr int MaxAuthors = 5;
    constexpr int MaxAbstract = 1500;
    QString text = plainText(abstract);
    if (text.size() > MaxAbstract)
        text = text.left(MaxAbstract) + QStringLiteral("…");
    return {
        {QStringLiteral("id"), id},
        {QStringLiteral("title"), plainText(title)},
        {QStringLiteral("authors"), QJsonArray::fromStringList(authors.mid(0, MaxAuthors))},
        {QStringLiteral("moreAuthors"), moreAuthors || authors.size() > MaxAuthors},
        {QStringLiteral("firstAuthorOnly"), firstAuthorOnly},
        {QStringLiteral("year"), year},
        {QStringLiteral("venue"), plainText(venue)},
        {QStringLiteral("type"), type},
        {QStringLiteral("language"), language},
        {QStringLiteral("doi"), doiUrl(doi)},
        {QStringLiteral("citedBy"), citedBy},
        {QStringLiteral("openAccess"), openAccess},
        {QStringLiteral("fullTextUrl"), safeUrl(fullTextUrl)},
        {QStringLiteral("abstract"), text},
        {QStringLiteral("url"), safeUrl(url)},
    };
}

std::nullopt_t LiteratureSource::fail(SourceError *error, const char *code, const QString &message)
{
    if (error)
        *error = SourceError{QString::fromLatin1(code), message};
    return std::nullopt;
}

std::nullopt_t LiteratureSource::failHttp(SourceError *error, const QString &name, const HttpFetcher::Result &r)
{
    if (r.status == 429)
        return fail(error, "limit", QStringLiteral("%1 е приела колкото търсения разрешава за момента. Опитайте по-късно.").arg(name));
    if (r.status == 400)
        return fail(error, "query", QStringLiteral("%1 не разбра заявката. Опитайте с по-прости думи.").arg(name));
    return fail(error, "down", QStringLiteral("%1 не отговаря в момента.").arg(name));
}

void addParam(QUrlQuery &query, const char *name, const QString &value)
{
    query.addQueryItem(QString::fromLatin1(name), QString::fromLatin1(QUrl::toPercentEncoding(value)));
}

QString safeUrl(const QString &url)
{
    return url.startsWith(QLatin1String("https://")) || url.startsWith(QLatin1String("http://")) ? url : QString();
}

QString plainText(QString s)
{
    // Таг започва с буква веднага след "<" - така "p < 0.05" остава цяло.
    static const QRegularExpression tags(QStringLiteral("</?[a-zA-Z][^>]*>"));
    s.remove(tags);
    s.replace(QLatin1String("&lt;"), QLatin1String("<"));
    s.replace(QLatin1String("&gt;"), QLatin1String(">"));
    s.replace(QLatin1String("&quot;"), QLatin1String("\""));
    s.replace(QLatin1String("&#39;"), QLatin1String("'"));
    s.replace(QLatin1String("&nbsp;"), QLatin1String(" "));
    s.replace(QLatin1String("&amp;"), QLatin1String("&"));
    return s.simplified();
}

QString doiUrl(const QString &doi)
{
    static const QRegularExpression prefix(QStringLiteral("^(https?://(dx\\.)?doi\\.org/|doi:\\s*)"),
                                           QRegularExpression::CaseInsensitiveOption);
    QString id = doi.trimmed();
    id.remove(prefix);
    return id.startsWith(QLatin1String("10.")) ? QStringLiteral("https://doi.org/") + id : QString();
}
