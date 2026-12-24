// Тестове за Google Vision: настройките, броячът, четенето на отговора и
// изпращането - към фалшив сървър на същия компютър. До Google не стига нищо.

#include "fakegoogle.h"
#include "visionclient.h"
#include "visionsettings.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

namespace {

// Истински отговор на Google при измислен ключ (съкратен).
const QByteArray kBadKey = R"({"error": {"code": 400, "message": "API key not valid. Please pass a valid API key.",
    "status": "INVALID_ARGUMENT", "details": [{"@type": "type.googleapis.com/google.rpc.ErrorInfo",
    "reason": "API_KEY_INVALID", "domain": "googleapis.com", "metadata": {"service": "vision.googleapis.com"}}]}})";

} // namespace

class TestVision : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void settingsAreRememberedAndTheKeyIsEncrypted();
    void isHiddenUnlessTheSettingsFileAsksForIt();
    void unsafeEndpointIsIgnored();
    void usageCountsPerGoogleMonth();
    void uploadIsSmallAndGray();
    void joinsPunctuationAndLines();
    void emptyPageHasNoWords();
    void explainsErrors_data();
    void explainsErrors();
    void sendsKeyInHeaderAndReadsWords();
    void retriesWhenTheServerIsBusy();
    void badKeyIsNotRetriedOrCounted();
    void stopsAtTheMonthlyLimit();
    void noInternet();

private:
    VisionSettings settingsFor(const FakeGoogle &google, int limit = 1000) const;
    VisionUsage usage() const { return VisionUsage(m_ini); }

    std::unique_ptr<QTemporaryDir> m_dir;
    QString m_ini;
};

void TestVision::init()
{
    m_dir = std::make_unique<QTemporaryDir>();
    m_ini = m_dir->filePath("settings.ini");
}

VisionSettings TestVision::settingsFor(const FakeGoogle &google, int limit) const
{
    VisionSettings s;
    s.enabled = true;
    s.apiKey = QStringLiteral("test-key-123");
    s.endpoint = google.url();
    s.monthlyLimit = limit;
    return s;
}

void TestVision::settingsAreRememberedAndTheKeyIsEncrypted()
{
    const VisionSettings empty = VisionSettings::load(m_ini);
    QVERIFY(!empty.enabled && !empty.isReady()); // без изрично включване нищо не се праща
    QCOMPARE(empty.monthlyLimit, 1000);

    VisionSettings s;
    s.enabled = true;
    s.apiKey = QStringLiteral("test-key-123");
    s.monthlyLimit = 250;
    QString error;
    QVERIFY2(s.save(&error, m_ini), qPrintable(error));
    const VisionSettings loaded = VisionSettings::load(m_ini);
    QVERIFY(loaded.isReady());
    QCOMPARE(loaded.apiKey, s.apiKey);
    QCOMPARE(loaded.monthlyLimit, 250);
    QCOMPARE(loaded.endpoint, VisionSettings::defaultEndpoint());

    QFile file(m_ini);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray text = file.readAll();
    file.close(); // докато е отворен, Windows не позволява да бъде презаписан
    QVERIFY(!text.contains("test-key-123"));
    QVERIFY(!text.contains(QByteArray("test-key-123").toBase64()));

    s.apiKey.clear();
    QVERIFY2(s.save(&error, m_ini), qPrintable(error));
    QVERIFY(VisionSettings::load(m_ini).apiKey.isEmpty()); // изтритият ключ е изтрит
}

void TestVision::isHiddenUnlessTheSettingsFileAsksForIt()
{
    QVERIFY(!VisionSettings::isOffered(m_ini));
    QSettings(m_ini, QSettings::IniFormat).setValue("features/google_check", true);
    QVERIFY(VisionSettings::isOffered(m_ini));
}

void TestVision::unsafeEndpointIsIgnored()
{
    QVERIFY(VisionSettings::isSafeEndpoint(QUrl("https://eu-vision.googleapis.com/v1/images:annotate")));
    QVERIFY(VisionSettings::isSafeEndpoint(QUrl("http://127.0.0.1:8080/x")));
    QVERIFY(!VisionSettings::isSafeEndpoint(QUrl("http://vision.googleapis.com/v1/images:annotate"))); // ключът би пътувал в прав текст
    QVERIFY(!VisionSettings::isSafeEndpoint(QUrl()));
    QSettings(m_ini, QSettings::IniFormat).setValue("vision/endpoint", "http://example.com/");
    QCOMPARE(VisionSettings::load(m_ini).endpoint, VisionSettings::defaultEndpoint());
}

void TestVision::usageCountsPerGoogleMonth()
{
    const auto utc = [](const char *text) { return QDateTime::fromString(QString::fromLatin1(text), Qt::ISODate); };
    VisionUsage u = usage();
    const QDateTime december = utc("2026-12-31T23:00:00Z");
    QVERIFY(u.take(2, december));
    QVERIFY(u.take(2, december));
    QVERIFY(!u.take(2, december)); // лимитът е достигнат
    QCOMPARE(u.used(december), 2);
    u.giveBack(december);
    QCOMPARE(u.used(december), 1);
    // 1 януари, 05:00 UTC: в България вече е нов месец, а в Калифорния - не.
    QCOMPARE(u.used(utc("2027-01-01T05:00:00Z")), 1);
    QCOMPARE(u.used(utc("2027-01-01T08:30:00Z")), 0);
    QCOMPARE(VisionUsage::billingMonth(utc("2027-07-01T07:30:00Z")), QStringLiteral("2027-07")); // лятно часово време
}

void TestVision::uploadIsSmallAndGray()
{
    QImage page(3000, 4800, QImage::Format_RGB32);
    page.fill(Qt::red);
    const Vision::Upload upload = Vision::prepare(page);
    const QImage sent = QImage::fromData(upload.jpeg);
    QCOMPARE(sent.size(), QSize(1500, 2400));
    QCOMPARE(upload.scale, 0.5);
    QVERIFY(sent.isGrayscale());

    const QJsonObject request = QJsonDocument::fromJson(Vision::requestBody(upload.jpeg)).object()["requests"].toArray().first().toObject();
    QCOMPARE(QByteArray::fromBase64(request["image"].toObject()["content"].toString().toLatin1()), upload.jpeg);
    QCOMPARE(request["features"].toArray().first().toObject()["type"].toString(), QStringLiteral("DOCUMENT_TEXT_DETECTION"));
}

void TestVision::joinsPunctuationAndLines()
{
    // "(сърце), 37" на един ред и "интер-" на следващия. Снимката е смалена двойно.
    const QByteArray body = replyWith({word("(", 0, ""), word("сърце", 10, "", 0.7), word(")", 60, "", 0.2), word(",", 70, "SPACE"),
                                       word("37", 90, "EOL_SURE_SPACE"), word("интер", 0, "HYPHEN")});
    VisionError error;
    const auto words = Vision::readReply(200, body, 0.5, &error);
    QVERIFY(words);
    QCOMPARE(words->size(), 3);
    QCOMPARE(words->at(0).text, QStringLiteral("(сърце),"));
    QCOMPARE(words->at(0).confidence, 70.0); // скобите не свалят увереността
    QCOMPARE(words->at(0).box.topLeft(), QPoint(0, 40)); // обратно в пикселите на снимката
    QCOMPARE(words->at(0).box.right(), 160);
    QCOMPARE(words->at(1).text, QStringLiteral("37"));
    QCOMPARE(words->at(1).line, words->at(0).line);
    QCOMPARE(words->at(2).text, QStringLiteral("интер-"));
    QVERIFY(words->at(2).line > words->at(1).line);
}

void TestVision::emptyPageHasNoWords()
{
    VisionError error;
    const auto words = Vision::readReply(200, R"({"responses": [{}]})", 1, &error); // така отговаря за празен лист
    QVERIFY(words && words->isEmpty());
    QVERIFY(!Vision::readReply(200, "<html>", 1, &error));
    QVERIFY(!Vision::readReply(200, R"({"responses": [{"error": {"code": 3, "message": "Bad image data."}}]})", 1, &error));
    QVERIFY(error.message.contains(QStringLiteral("Bad image data")) && !error.stopAll);
}

void TestVision::explainsErrors_data()
{
    QTest::addColumn<int>("status");
    QTest::addColumn<QByteArray>("body");
    QTest::addColumn<QString>("mentions");
    QTest::addColumn<bool>("stopAll");
    const auto withReason = [](const char *reason) {
        return QByteArray(R"({"error": {"message": "x", "details": [{"reason": ")") + reason + R"("}]}})";
    };
    QTest::newRow("грешен ключ") << 400 << kBadKey << "не приема ключа" << true;
    QTest::newRow("неактивна услуга") << 403 << withReason("SERVICE_DISABLED") << "Cloud Vision API" << true;
    QTest::newRow("без платежна сметка") << 403 << withReason("BILLING_DISABLED") << "Billing" << true;
    QTest::newRow("ключ за друга услуга") << 403 << withReason("API_KEY_SERVICE_BLOCKED") << "ограничен" << true;
    QTest::newRow("квота") << 429 << withReason("RATE_LIMIT_EXCEEDED") << "Квотата" << true;
    QTest::newRow("сървърът е паднал") << 503 << QByteArray("oops") << "503" << false;
    QTest::newRow("друго") << 400 << QByteArray(R"({"error": {"message": "Request payload size exceeds the limit"}})") << "payload size" << false;
}

void TestVision::explainsErrors()
{
    QFETCH(int, status);
    QFETCH(QByteArray, body);
    QFETCH(QString, mentions);
    QFETCH(bool, stopAll);
    VisionError error;
    QVERIFY(!Vision::readReply(status, body, 1, &error));
    QVERIFY2(error.message.contains(mentions), qPrintable(error.message));
    QCOMPARE(error.stopAll, stopAll);
}

void TestVision::sendsKeyInHeaderAndReadsWords()
{
    FakeGoogle google;
    google.replies << FakeGoogle::Reply{200, replyWith({word("сърце", 10, "LINE_BREAK")})};
    VisionClient client(settingsFor(google), usage());
    QSignalSpy finished(&client, &VisionClient::finished);
    client.read(7, Vision::prepare(QImage(200, 300, QImage::Format_RGB32)));
    QVERIFY(finished.wait(5000));
    QCOMPARE(finished[0][0].toInt(), 7);
    QCOMPARE(finished[0][1].value<QList<OcrWord>>().first().text, QStringLiteral("сърце"));

    const QByteArray headers = google.requests.first().left(google.requests.first().indexOf("\r\n\r\n"));
    QVERIFY(headers.toLower().contains("x-goog-api-key: test-key-123"));
    QVERIFY(!headers.left(headers.indexOf("\r\n")).contains("test-key")); // не и в адреса
    QCOMPARE(usage().used(), 1);
}

void TestVision::retriesWhenTheServerIsBusy()
{
    FakeGoogle google;
    google.replies << FakeGoogle::Reply{503, "{}"} << FakeGoogle::Reply{200, replyWith({word("сърце", 10, "LINE_BREAK")})};
    VisionClient client(settingsFor(google), usage());
    client.setRetryDelayMs(1);
    QSignalSpy finished(&client, &VisionClient::finished);
    client.read(1, Vision::prepare(QImage(200, 300, QImage::Format_RGB32)));
    QVERIFY(finished.wait(5000));
    QCOMPARE(google.requests.size(), 2);
    QCOMPARE(usage().used(), 1); // неуспешният опит не се брои

    google.replies.clear(); // оттук нататък - само грешка 500
    QSignalSpy failed(&client, &VisionClient::failed);
    client.read(2, Vision::prepare(QImage(200, 300, QImage::Format_RGB32)));
    QVERIFY(failed.wait(5000));
    QCOMPARE(google.requests.size(), 5); // три опита, после се отказва
    QCOMPARE(failed.size(), 1);
}

void TestVision::badKeyIsNotRetriedOrCounted()
{
    FakeGoogle google;
    google.replies << FakeGoogle::Reply{400, kBadKey};
    VisionClient client(settingsFor(google), usage());
    QSignalSpy failed(&client, &VisionClient::failed);
    client.read(1, Vision::prepare(QImage(200, 300, QImage::Format_RGB32)));
    QVERIFY(failed.wait(5000));
    const VisionError error = failed[0][1].value<VisionError>();
    QVERIFY(error.stopAll);
    QVERIFY(!error.message.contains(QStringLiteral("test-key")));
    QCOMPARE(google.requests.size(), 1);
    QCOMPARE(usage().used(), 0);
}

void TestVision::stopsAtTheMonthlyLimit()
{
    FakeGoogle google;
    google.replies << FakeGoogle::Reply{200, replyWith({word("сърце", 10, "LINE_BREAK")})};
    VisionClient client(settingsFor(google, 1), usage());
    QSignalSpy finished(&client, &VisionClient::finished), failed(&client, &VisionClient::failed);
    const Vision::Upload page = Vision::prepare(QImage(200, 300, QImage::Format_RGB32));
    client.read(1, page);
    client.read(2, page); // над лимита - изобщо не се изпраща
    QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 5000);
    QTRY_COMPARE_WITH_TIMEOUT(failed.size(), 1, 5000);
    QCOMPARE(failed[0][0].toInt(), 2);
    QVERIFY(failed[0][1].value<VisionError>().stopAll);
    QCOMPARE(google.requests.size(), 1);
}

void TestVision::noInternet()
{
    VisionSettings s;
    {
        FakeGoogle closed;
        s = settingsFor(closed);
    } // сървърът вече го няма - никой не слуша на този адрес
    VisionClient client(s, usage());
    QSignalSpy failed(&client, &VisionClient::failed);
    client.read(1, Vision::prepare(QImage(200, 300, QImage::Format_RGB32)));
    QVERIFY(failed.wait(10000));
    const VisionError error = failed[0][1].value<VisionError>();
    QVERIFY(!error.stopAll); // интернетът може да се върне
    QVERIFY(error.message.contains(QStringLiteral("интернет")));
    QCOMPARE(usage().used(), 0);
}

QTEST_GUILESS_MAIN(TestVision)
#include "tst_vision.moc"
