#include "visionclient.h"

#include <QBuffer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>

#include <algorithm>
#include <utility>

namespace {

// Стига за четене на дребен шрифт, а копието е под 1 MB и се качва бързо.
constexpr int kLongEdge = 2400;
constexpr int kJpegQuality = 85;
// Колко пъти се изпраща страница, ако сървърът е претоварен.
constexpr int kAttempts = 3;

// boundingBox -> правоъгълник. Координата 0 изобщо липсва в JSON отговора.
QRect boxOf(const QJsonObject &element, double scale)
{
    const QJsonArray corners = element.value(QStringLiteral("boundingBox")).toObject().value(QStringLiteral("vertices")).toArray();
    if (corners.isEmpty())
        return {};
    double left = 1e9, top = 1e9, right = 0, bottom = 0;
    for (const QJsonValue &corner : corners) {
        const double x = corner.toObject().value(QStringLiteral("x")).toDouble();
        const double y = corner.toObject().value(QStringLiteral("y")).toDouble();
        left = std::min(left, x);
        right = std::max(right, x);
        top = std::min(top, y);
        bottom = std::max(bottom, y);
    }
    return QRect(QPoint(qRound(left / scale), qRound(top / scale)), QPoint(qRound(right / scale), qRound(bottom / scale)));
}

// Google брои препинателните знаци за отделни "думи": "(сърце)," са четири.
// Тук се слепват обратно, докато отговорът не каже, че следва интервал или нов ред.
class WordJoiner
{
public:
    explicit WordJoiner(double scale) : m_scale(scale) {}

    void add(const QJsonObject &word)
    {
        const QJsonArray symbols = word.value(QStringLiteral("symbols")).toArray();
        QString text;
        QString brk; // какво има след последния знак
        for (const QJsonValue &value : symbols) {
            const QJsonObject symbol = value.toObject();
            text += symbol.value(QStringLiteral("text")).toString();
            brk = symbol.value(QStringLiteral("property")).toObject().value(QStringLiteral("detectedBreak")).toObject()
                      .value(QStringLiteral("type")).toString();
        }
        const bool letters = std::any_of(text.begin(), text.end(), [](QChar c) { return c.isLetterOrNumber(); });
        // Увереността е на най-несигурната част. Запетаите не се броят.
        if (letters || !m_hasLetters) {
            const double confidence = word.value(QStringLiteral("confidence")).toDouble() * 100;
            m_word.confidence = letters && m_hasLetters ? std::min(m_word.confidence, confidence) : confidence;
        }
        m_hasLetters = m_hasLetters || letters;
        m_word.text += text;
        m_word.box = m_word.box.united(boxOf(word, m_scale));

        const bool endOfLine = brk == QLatin1String("EOL_SURE_SPACE") || brk == QLatin1String("LINE_BREAK") || brk == QLatin1String("HYPHEN");
        if (brk == QLatin1String("HYPHEN"))
            m_word.text += QLatin1Char('-'); // пренесена дума: тирето не е сред знаците
        if (endOfLine || brk == QLatin1String("SPACE") || brk == QLatin1String("SURE_SPACE"))
            finishWord();
        if (endOfLine)
            ++m_line;
    }
    // Край на абзаца - винаги нов ред.
    void finishParagraph()
    {
        finishWord();
        ++m_line;
    }
    const QList<OcrWord> &words() const { return m_words; }

private:
    void finishWord()
    {
        if (!m_word.text.isEmpty()) {
            m_word.line = m_line;
            m_words << m_word;
        }
        m_word = {};
        m_hasLetters = false;
    }

    double m_scale;
    QList<OcrWord> m_words;
    OcrWord m_word; // думата, която се събира в момента
    bool m_hasLetters = false;
    int m_line = 0;
};

// Отговорите с грешка изглеждат така:
// {"error": {"code": 400, "message": "…", "status": "INVALID_ARGUMENT",
//            "details": [{"@type": "…ErrorInfo", "reason": "API_KEY_INVALID", …}]}}
VisionError explain(int httpStatus, const QJsonObject &error)
{
    QString reason;
    for (const QJsonValue &detail : error.value(QStringLiteral("details")).toArray()) {
        if (reason.isEmpty())
            reason = detail.toObject().value(QStringLiteral("reason")).toString();
    }
    const QString message = error.value(QStringLiteral("message")).toString();
    const QString status = error.value(QStringLiteral("status")).toString();

    if (reason == QLatin1String("API_KEY_INVALID"))
        return {QStringLiteral("Google не приема ключа. Проверете дали е копиран целият."), true};
    if (reason == QLatin1String("SERVICE_DISABLED"))
        return {QStringLiteral("В проекта в Google Cloud не е включен „Cloud Vision API“. Включете го и опитайте пак след няколко минути."), true};
    if (reason == QLatin1String("BILLING_DISABLED") || message.contains(QLatin1String("billing"), Qt::CaseInsensitive))
        return {QStringLiteral("Проектът в Google Cloud няма свързана платежна сметка (Billing). "
                               "Google я иска и за безплатните страници."), true};
    if (reason.startsWith(QLatin1String("API_KEY_"))) // API_KEY_SERVICE_BLOCKED, API_KEY_IP_ADDRESS_BLOCKED…
        return {QStringLiteral("Ключът е ограничен и не може да се ползва тук. Проверете в Google Cloud дали е разрешен за „Cloud Vision API“."), true};
    if (httpStatus == 429 || status == QLatin1String("RESOURCE_EXHAUSTED"))
        return {QStringLiteral("Квотата за проекта в Google Cloud е изчерпана."), true, true};
    if (httpStatus == 401 || httpStatus == 403)
        return {QStringLiteral("Google отказа достъп: %1").arg(message), true};
    if (httpStatus >= 500)
        return {QStringLiteral("Google в момента не отговаря (грешка %1).").arg(httpStatus), false, true};
    return {QStringLiteral("Google върна грешка %1: %2").arg(httpStatus).arg(message), false};
}

} // namespace

// --- чисти функции -----------------------------------------------------------

Vision::Upload Vision::prepare(const QImage &page)
{
    Upload upload;
    const int longEdge = std::max(page.width(), page.height());
    upload.scale = longEdge > kLongEdge ? double(kLongEdge) / longEdge : 1.0;
    QImage copy = page;
    if (upload.scale != 1.0)
        copy = page.scaled(qRound(page.width() * upload.scale), qRound(page.height() * upload.scale), Qt::IgnoreAspectRatio,
                           Qt::SmoothTransformation);
    QBuffer buffer(&upload.jpeg);
    buffer.open(QIODevice::WriteOnly);
    copy.convertToFormat(QImage::Format_Grayscale8).save(&buffer, "JPG", kJpegQuality);
    return upload;
}

QByteArray Vision::requestBody(const QByteArray &jpeg)
{
    // DOCUMENT_TEXT_DETECTION е за плътен текст (страници), TEXT_DETECTION - за
    // табели и етикети. Езикът не се подсказва: в библиотеката има книги на
    // различни езици, а с грешна подсказка Google чете по-лошо.
    const QJsonObject request{
        {QStringLiteral("image"), QJsonObject{{QStringLiteral("content"), QString::fromLatin1(jpeg.toBase64())}}},
        {QStringLiteral("features"), QJsonArray{QJsonObject{{QStringLiteral("type"), QStringLiteral("DOCUMENT_TEXT_DETECTION")}}}},
    };
    return QJsonDocument(QJsonObject{{QStringLiteral("requests"), QJsonArray{request}}}).toJson(QJsonDocument::Compact);
}

std::optional<QList<OcrWord>> Vision::readReply(int httpStatus, const QByteArray &body, double scale, VisionError *error)
{
    const QJsonObject json = QJsonDocument::fromJson(body).object();
    const auto fail = [error](const VisionError &e) -> std::optional<QList<OcrWord>> {
        if (error)
            *error = e;
        return std::nullopt;
    };
    if (httpStatus != 200)
        return fail(explain(httpStatus, json.value(QStringLiteral("error")).toObject()));
    const QJsonArray responses = json.value(QStringLiteral("responses")).toArray();
    if (responses.isEmpty())
        return fail({QStringLiteral("Google върна неочакван отговор."), false});
    // Заявката е приета, но точно тази снимка не е разчетена.
    const QJsonObject response = responses.first().toObject();
    const QJsonObject imageError = response.value(QStringLiteral("error")).toObject();
    if (!imageError.isEmpty())
        return fail({QStringLiteral("Google не можа да прочете снимката: %1").arg(imageError.value(QStringLiteral("message")).toString()), false});

    // страница -> блок -> абзац -> дума -> знак. Ако няма текст, няма и fullTextAnnotation.
    WordJoiner joiner(scale > 0 ? scale : 1.0);
    const QJsonArray pages = response.value(QStringLiteral("fullTextAnnotation")).toObject().value(QStringLiteral("pages")).toArray();
    for (const QJsonValue &page : pages) {
        for (const QJsonValue &block : page.toObject().value(QStringLiteral("blocks")).toArray()) {
            for (const QJsonValue &paragraph : block.toObject().value(QStringLiteral("paragraphs")).toArray()) {
                for (const QJsonValue &word : paragraph.toObject().value(QStringLiteral("words")).toArray())
                    joiner.add(word.toObject());
                joiner.finishParagraph();
            }
        }
    }
    return joiner.words();
}

// --- VisionClient ------------------------------------------------------------

VisionClient::VisionClient(VisionSettings settings, VisionUsage usage, QObject *parent)
    : QObject(parent)
    , m_settings(std::move(settings))
    , m_usage(std::move(usage))
    , m_network(new QNetworkAccessManager(this))
{
    qRegisterMetaType<VisionError>();
}

void VisionClient::read(int pageId, const Vision::Upload &page)
{
    send(pageId, Vision::requestBody(page.jpeg), page.scale, 1);
}

void VisionClient::send(int pageId, const QByteArray &body, double scale, int attempt)
{
    // Страницата се брои преди изпращането: ако програмата спре по средата,
    // броячът може да покаже повече от истинското, но никога по-малко.
    if (!m_usage.take(m_settings.monthlyLimit)) {
        const VisionError error{QStringLiteral("Лимитът от %1 страници за месеца е достигнат.").arg(m_settings.monthlyLimit), true};
        // Чрез QTimer: сигналът винаги идва след края на read(), не по средата му.
        QTimer::singleShot(0, this, [this, pageId, error] { emit failed(pageId, error); });
        return;
    }
    QNetworkRequest request(m_settings.endpoint);
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json; charset=utf-8"));
    request.setRawHeader("x-goog-api-key", m_settings.apiKey.toUtf8());
    // Без пренасочване - иначе ключът може да отиде на друг адрес.
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(30000);
    QNetworkReply *reply = m_network->post(request, body);
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, pageId, body, scale, attempt] { onReply(reply, pageId, body, scale, attempt); });
}

void VisionClient::onReply(QNetworkReply *reply, int pageId, const QByteArray &body, double scale, int attempt)
{
    reply->deleteLater();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    VisionError error;
    if (status == 0) {
        // Няма отговор. Ако връзката е прекъснала по средата, може и да е
        // прочетена - тогава остава преброена.
        const auto kind = reply->error();
        const bool neverSent = kind == QNetworkReply::HostNotFoundError || kind == QNetworkReply::ConnectionRefusedError;
        if (neverSent)
            m_usage.giveBack();
        error = neverSent ? VisionError{QStringLiteral("Няма връзка с Google. Има ли интернет?")}
                          : VisionError{QStringLiteral("Връзката с Google прекъсна."), false, true};
    } else if (const auto words = Vision::readReply(status, reply->readAll(), scale, &error)) {
        emit finished(pageId, *words);
        return;
    } else if (status != 200) {
        m_usage.giveBack();
    }
    if (error.temporary && attempt < kAttempts) {
        // Всяко следващо чакане е по-дълго: 2 и 4 секунди.
        QTimer::singleShot(m_retryDelayMs * attempt, this,
                           [this, pageId, body, scale, attempt] { send(pageId, body, scale, attempt + 1); });
        return;
    }
    emit failed(pageId, error);
}
