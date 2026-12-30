// Тестове за четенето на заден план: пътят на страницата от снимката до
// готовия текст. Вместо Tesseract и мрежата четат подадени функции, а вместо
// Google отговаря фалшив сървър.

#include "fakegoogle.h"
#include "pagereader.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QThread>
#include <QtTest>

using Answer = Dispute::Answer;

namespace {

OcrWord ourWord(const QString &text, int x)
{
    OcrWord w;
    w.text = text;
    w.confidence = 95;
    w.box = QRect(x, 20, 10 * int(text.size()), 20);
    return w;
}

// "Прочита" винаги едно и също: "сърце бие".
PageReading readsTwoWords(const QImage &page, const std::atomic_bool *)
{
    PageReading r;
    r.page = page;
    r.words = {ourWord(QStringLiteral("сърце"), 10), ourWord(QStringLiteral("бие"), 100)};
    return r;
}

} // namespace

class TestPageReader : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void readsWithoutAi();
    void networkChecksThePage();
    void pageStaysReadWhenTheNetworkFails();
    void badPhotoIsReportedWithoutWaitingForTheNetwork();
    void distantPhotoIsStillChecked();
    void networkTakesOverWhenGoogleStops();
    void googleConfirmsAndDisputes();
    void takesAllFromGoogle();
    void tooManyDifferencesAskForNewPhoto();
    void badPhotoIsNotSentUntilAccepted();
    void rotatedPhotoIsSavedUpright();
    void stopsSendingWhenTheKeyIsRefused();
    void checksLaterWhenGoogleIsTurnedOn();
    void removedPageIsStopped();

private:
    QString photo(const QSize &size = QSize(300, 400));
    VisionSettings settingsFor(const FakeGoogle &google) const;
    VisionUsage usage() const { return VisionUsage(m_dir->filePath("settings.ini")); }

    std::unique_ptr<QTemporaryDir> m_dir;
    int m_photos = 0;
};

void TestPageReader::init()
{
    m_dir = std::make_unique<QTemporaryDir>();
}

QString TestPageReader::photo(const QSize &size)
{
    const QString path = m_dir->filePath(QStringLiteral("%1.jpg").arg(++m_photos));
    QImage image(size, QImage::Format_RGB32);
    image.fill(Qt::white);
    image.save(path);
    return path;
}

VisionSettings TestPageReader::settingsFor(const FakeGoogle &google) const
{
    VisionSettings s;
    s.enabled = true;
    s.apiKey = QStringLiteral("test-key-123");
    s.endpoint = google.url();
    return s;
}

void TestPageReader::readsWithoutAi()
{
    PageReader reader(nullptr, readsTwoWords, nullptr);
    const int first = reader.add(photo()), second = reader.add(photo());
    QCOMPARE(reader.unfinished(), 2);
    QTRY_COMPARE_WITH_TIMEOUT(reader.unfinished(), 0, 5000);
    QVERIFY(first != second);
    const ScannedPage *page = reader.page(first);
    QCOMPARE(page->text.words.size(), 2);
    QVERIFY(!page->checkedBy && !page->isBad());
    QCOMPARE(page->text.open(), 0);
}

void TestPageReader::networkChecksThePage()
{
    QList<OcrWord> given; // какво е получила мрежата
    PageReader reader(nullptr, readsTwoWords, [&given](const QImage &page, const QList<OcrWord> &words, QString *, const std::atomic_bool *) {
        given = words;
        QList<OcrWord> second = words;
        second[1].text = page.isNull() ? QString() : QStringLiteral("пие");
        return std::optional(second);
    });
    QStringList states;
    connect(&reader, &PageReader::changed, this, [&](int id) { states << QString::number(int(reader.page(id)->state)); });
    const int id = reader.add(photo());
    QTRY_COMPARE_WITH_TIMEOUT(reader.unfinished(), 0, 5000);
    const ScannedPage *page = reader.page(id);
    QVERIFY(page->checkedBy == SecondReader::Network);
    QCOMPARE(given.size(), 2);
    QCOMPARE(page->text.open(), 1);
    QCOMPARE(page->text.disputes[0].other, QStringLiteral("пие"));
    QCOMPARE(states, QStringList({"1", "2"})); // първо "проверява се", после "готова"
    QVERIFY(reader.unverified().isEmpty());

    // "Приеми за всички места" важи само за Google.
    reader.takeAllFromGoogle(id);
    QCOMPARE(page->text.open(), 1);
}

void TestPageReader::pageStaysReadWhenTheNetworkFails()
{
    PageReader reader(nullptr, readsTwoWords, [](const QImage &, const QList<OcrWord> &, QString *error, const std::atomic_bool *) {
        *error = QStringLiteral("Липсва модел.");
        return std::optional<QList<OcrWord>>();
    });
    const int id = reader.add(photo());
    QTRY_COMPARE_WITH_TIMEOUT(reader.unfinished(), 0, 5000);
    const ScannedPage *page = reader.page(id);
    QVERIFY(!page->checkedBy && !page->isBad());
    QCOMPARE(page->note, QStringLiteral("Липсва модел."));
    QCOMPARE(page->text.words.size(), 2); // текстът е наличен и без проверката
    QCOMPARE(reader.unverified(), QList<int>{id});
}

void TestPageReader::badPhotoIsReportedWithoutWaitingForTheNetwork()
{
    std::atomic_int checks = 0;
    PageReader reader(nullptr, [](const QImage &page, const std::atomic_bool *stop) {
        PageReading r = readsTwoWords(page, stop);
        r.problems << QStringLiteral("Размазана е.");
        return r;
    }, [&checks](const QImage &, const QList<OcrWord> &words, QString *, const std::atomic_bool *) {
        ++checks;
        return std::optional(words);
    });
    const int id = reader.add(photo());
    QTRY_COMPARE_WITH_TIMEOUT(reader.unfinished(), 0, 5000);
    QVERIFY(reader.page(id)->isBad());
    QCOMPARE(checks.load(), 0);
    reader.accept(id); // "Добре е така" - вече си струва
    QTRY_VERIFY_WITH_TIMEOUT(reader.page(id)->checkedBy == SecondReader::Network, 5000);
    QCOMPARE(checks.load(), 1);
}

// Дребните букви не правят снимката лоша: тя се проверява както всяка друга, а
// съветът "Приближете камерата" само стига до прозореца.
void TestPageReader::distantPhotoIsStillChecked()
{
    PageReader reader(nullptr, [](const QImage &page, const std::atomic_bool *stop) {
        PageReading r = readsTwoWords(page, stop);
        r.tooFar = true;
        return r;
    }, [](const QImage &, const QList<OcrWord> &words, QString *, const std::atomic_bool *) {
        return std::optional(words);
    });
    const int id = reader.add(photo());
    QTRY_COMPARE_WITH_TIMEOUT(reader.unfinished(), 0, 5000);
    QVERIFY(reader.page(id)->tooFar);
    QVERIFY(!reader.page(id)->isBad());
    QVERIFY(reader.page(id)->checkedBy == SecondReader::Network);
}

// Google отказва (напр. свършил е лимитът): страницата не остава непроверена.
void TestPageReader::networkTakesOverWhenGoogleStops()
{
    FakeGoogle google;
    google.replies << FakeGoogle::Reply{400, R"({"error": {"details": [{"reason": "API_KEY_INVALID"}]}})"};
    PageReader reader(nullptr, readsTwoWords, [](const QImage &, const QList<OcrWord> &words, QString *, const std::atomic_bool *) {
        return std::optional(words);
    });
    reader.setVision(settingsFor(google), usage());
    QSignalSpy stopped(&reader, &PageReader::visionStopped);
    const int id = reader.add(photo());
    QTRY_COMPARE_WITH_TIMEOUT(reader.unfinished(), 0, 5000);
    QCOMPARE(stopped.size(), 1);
    QCOMPARE(google.requests.size(), 1);
    QVERIFY(reader.page(id)->checkedBy == SecondReader::Network);
    QVERIFY(reader.page(id)->note.isEmpty());
}

void TestPageReader::googleConfirmsAndDisputes()
{
    FakeGoogle google;
    google.replies << FakeGoogle::Reply{200, replyWith({word("сърце", 10, "SPACE"), word("пие", 100, "LINE_BREAK")})};
    PageReader reader(nullptr, readsTwoWords, nullptr);
    reader.setVision(settingsFor(google), usage());
    const int id = reader.add(photo());
    QTRY_COMPARE_WITH_TIMEOUT(reader.unfinished(), 0, 5000);
    const ScannedPage *page = reader.page(id);
    QVERIFY(page->checkedBy == SecondReader::Google);
    QCOMPARE(page->text.open(), 1);
    QCOMPARE(page->text.disputes[0].ours, QStringLiteral("бие"));
    QCOMPARE(page->text.disputes[0].other, QStringLiteral("пие"));

    // Без отговор остава нашият текст. Отговорът на библиотекаря го сменя.
    QCOMPARE(page->text.result().last().text, QStringLiteral("бие"));
    reader.answer(id, 0, Answer::Typed, QStringLiteral("бие."));
    QCOMPARE(page->text.open(), 0);
    QCOMPARE(page->text.result().last().text, QStringLiteral("бие."));
}

// "Приеми Google за всички места": отговореното дотогава не се променя.
void TestPageReader::takesAllFromGoogle()
{
    PageReader reader(nullptr, [](const QImage &page, const std::atomic_bool *stop) {
        PageReading r = readsTwoWords(page, stop);
        r.words << ourWord(QStringLiteral("често"), 200);
        return r;
    }, nullptr);
    const int id = reader.add(photo());
    const auto text = [&reader, id] {
        QStringList words;
        for (const OcrWord &w : reader.page(id)->text.result())
            words << w.text;
        return words.join(QLatin1Char(' '));
    };
    QTRY_COMPARE_WITH_TIMEOUT(reader.unfinished(), 0, 5000);
    reader.takeAllFromGoogle(id); // Google още не я е чел - няма какво да се приеме
    QCOMPARE(text(), QStringLiteral("сърце бие често"));

    FakeGoogle google;
    google.replies << FakeGoogle::Reply{200, replyWith({word("сърна", 10, "SPACE"), word("бие", 100, "SPACE"), word("честно", 200, "LINE_BREAK")})};
    reader.setVision(settingsFor(google), usage());
    reader.checkMissing();
    QTRY_VERIFY_WITH_TIMEOUT(reader.page(id)->checkedBy, 5000);
    QCOMPARE(reader.page(id)->text.open(), 2);
    reader.answer(id, 0, Answer::Ours);
    reader.takeAllFromGoogle(id);
    QCOMPARE(reader.page(id)->text.open(), 0);
    QCOMPARE(text(), QStringLiteral("сърце бие честно"));
}

// Двата прочита се разминават през дума: по-бързо е да се снима пак.
void TestPageReader::tooManyDifferencesAskForNewPhoto()
{
    constexpr int kWords = 30;
    PageReader reader(nullptr, [](const QImage &page, const std::atomic_bool *) {
        PageReading r;
        r.page = page;
        for (int i = 0; i < kWords; ++i)
            r.words << ourWord(QStringLiteral("сърце"), 10 + 70 * i);
        return r;
    }, nullptr);
    QJsonArray words;
    for (int i = 0; i < kWords; ++i)
        words << word(i % 2 ? QStringLiteral("сърце") : QStringLiteral("камък"), 10 + 70 * i, i + 1 < kWords ? "SPACE" : "LINE_BREAK");
    FakeGoogle google;
    google.replies << FakeGoogle::Reply{200, replyWith(words)};
    reader.setVision(settingsFor(google), usage());
    const int id = reader.add(photo());
    QTRY_COMPARE_WITH_TIMEOUT(reader.unfinished(), 0, 5000);
    QCOMPARE(reader.page(id)->text.open(), kWords / 2);
    QVERIFY(reader.page(id)->isBad());
    QVERIFY(reader.page(id)->problems.first().contains(QStringLiteral("се разминават на 15 места")));
    reader.accept(id); // "Добре е така" - остават въпросите
    QVERIFY(!reader.page(id)->isBad());
    QCOMPARE(google.requests.size(), 1); // не се праща втори път
}

void TestPageReader::badPhotoIsNotSentUntilAccepted()
{
    FakeGoogle google;
    google.replies << FakeGoogle::Reply{200, replyWith({word("сърце", 10, "SPACE"), word("бие", 100, "LINE_BREAK")})};
    PageReader reader(nullptr, [](const QImage &page, const std::atomic_bool *stop) {
        PageReading r = readsTwoWords(page, stop);
        r.problems << QStringLiteral("Размазана е.");
        return r;
    }, nullptr);
    reader.setVision(settingsFor(google), usage());
    const int id = reader.add(photo());
    QTRY_COMPARE_WITH_TIMEOUT(reader.unfinished(), 0, 5000);
    QVERIFY(reader.page(id)->isBad());
    QCOMPARE(google.requests.size(), 0); // лимитът не се хаби за лоша снимка

    reader.accept(id);
    QTRY_VERIFY_WITH_TIMEOUT(reader.page(id)->checkedBy, 5000);
    QVERIFY(!reader.page(id)->isBad());
    QCOMPARE(google.requests.size(), 1);

    // Приетото се връща назад (напр. страницата вече не е корицата).
    reader.accept(id, false);
    QVERIFY(reader.page(id)->isBad());
}

void TestPageReader::rotatedPhotoIsSavedUpright()
{
    PageReader reader(nullptr, [](const QImage &page, const std::atomic_bool *stop) {
        PageReading r = readsTwoWords(page.transformed(QTransform().rotate(90)), stop);
        r.rotated = 90;
        return r;
    }, nullptr);
    const QString path = photo(QSize(400, 300)); // снимана настрани
    const int id = reader.add(path);
    QTRY_COMPARE_WITH_TIMEOUT(reader.unfinished(), 0, 5000);
    QCOMPARE(reader.page(id)->rotated, 90);
    QCOMPARE(QImage(path).size(), QSize(300, 400));
}

void TestPageReader::stopsSendingWhenTheKeyIsRefused()
{
    FakeGoogle google;
    google.replies << FakeGoogle::Reply{400, R"({"error": {"details": [{"reason": "API_KEY_INVALID"}]}})"};
    PageReader reader(nullptr, readsTwoWords, nullptr);
    reader.setVision(settingsFor(google), usage());
    QSignalSpy stopped(&reader, &PageReader::visionStopped);
    const int first = reader.add(photo());
    QTRY_COMPARE_WITH_TIMEOUT(reader.unfinished(), 0, 5000);
    QCOMPARE(stopped.size(), 1);
    QVERIFY(!reader.usesVision());
    QVERIFY(!reader.page(first)->note.isEmpty()); // страницата е прочетена, но не е проверена
    QCOMPARE(reader.page(first)->text.words.size(), 2);

    reader.add(photo()); // следващата изобщо не се праща
    QTRY_COMPARE_WITH_TIMEOUT(reader.unfinished(), 0, 5000);
    QCOMPARE(google.requests.size(), 1);
    QCOMPARE(stopped.size(), 1);
}

void TestPageReader::checksLaterWhenGoogleIsTurnedOn()
{
    PageReader reader(nullptr, [](const QImage &page, const std::atomic_bool *stop) {
        PageReading r = readsTwoWords(page, stop);
        r.words[1].doubtful = true;
        return r;
    }, nullptr);
    const int id = reader.add(photo());
    QTRY_COMPARE_WITH_TIMEOUT(reader.unfinished(), 0, 5000);
    QCOMPARE(reader.page(id)->text.open(), 1);
    reader.answer(id, 0, Answer::Typed, QStringLiteral("пее"));

    FakeGoogle google;
    google.replies << FakeGoogle::Reply{200, replyWith({word("сърце", 10, "SPACE"), word("пее", 100, "LINE_BREAK")})};
    reader.setVision(settingsFor(google), usage());
    reader.checkMissing();
    QTRY_VERIFY_WITH_TIMEOUT(reader.page(id)->checkedBy, 5000);
    QCOMPARE(reader.page(id)->text.open(), 0); // вече отговореното не се пита пак
    QCOMPARE(reader.page(id)->text.result().last().text, QStringLiteral("пее"));
}

void TestPageReader::removedPageIsStopped()
{
    std::atomic_bool started = false, stopped = false;
    PageReader reader(nullptr, [&](const QImage &page, const std::atomic_bool *stop) {
        started = true;
        while (!*stop)
            QThread::msleep(5);
        stopped = true;
        return readsTwoWords(page, stop);
    }, nullptr);
    const int id = reader.add(photo());
    QTRY_VERIFY_WITH_TIMEOUT(started.load(), 5000);
    reader.remove(id);
    QTRY_VERIFY_WITH_TIMEOUT(stopped.load(), 5000);
    QVERIFY(!reader.page(id));
    QCOMPARE(reader.unfinished(), 0);
}

QTEST_GUILESS_MAIN(TestPageReader)
#include "tst_pagereader.moc"
