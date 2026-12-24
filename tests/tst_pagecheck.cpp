// Тестове за проверките без интернет: размазана, обърната, празна или
// отрязана страница. Последните два теста четат с истинския Tesseract.

#include "pagecheck.h"

#include <QPainter>
#include <QStandardPaths>
#include <QtTest>

class TestPageCheck : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void goodPageHasNoProblems();
    void unclearPageIsReported();
    void pageWithoutTextIsAskedAbout();
    void cutEdgeIsReported();
    void missedTextIsReported();
    void gapInTheMiddleIsReported();
    void manyDoubtfulWordsAreReported();
    void inkOutsideWordsIsMissedText();
    void pictureIsNotMissedText();
    void turnsUpsideDownPage();
    void readsPageWithShadow();

private:
    static OcrWord word(const QString &text, const QRect &box, int line, double confidence = 95);
    static QList<OcrWord> pageOfWords(int left, double confidence = 95);
    static QImage drawnPage(const QSize &size = QSize(1240, 1754));
};

void TestPageCheck::initTestCase()
{
    QStandardPaths::setTestModeEnabled(true);
}

OcrWord TestPageCheck::word(const QString &text, const QRect &box, int line, double confidence)
{
    OcrWord w;
    w.text = text;
    w.confidence = confidence;
    w.box = box;
    w.line = line;
    return w;
}

// 20 реда по 5 думи на лист 1000 x 1400, започващи от left.
QList<OcrWord> TestPageCheck::pageOfWords(int left, double confidence)
{
    QList<OcrWord> words;
    for (int line = 0; line < 20; ++line)
        for (int i = 0; i < 5; ++i)
            words << word(QStringLiteral("текст"), QRect(left + i * 140, 100 + line * 50, 110, 24), line, confidence);
    return words;
}

QImage TestPageCheck::drawnPage(const QSize &size)
{
    QImage page(size, QImage::Format_RGB32);
    page.fill(Qt::white);
    QPainter painter(&page);
    QFont font(QStringLiteral("Times New Roman"));
    font.setPixelSize(34);
    painter.setFont(font);
    painter.drawText(page.rect().adjusted(120, 140, -120, -140), Qt::TextWordWrap | Qt::AlignJustify, QStringLiteral(
        "Медицинската сестра посреща пациента и записва данните в досието. Първото измерване се прави "
        "след поне пет минути покой, защото бързото ходене и вълнението повишават пулса и кръвното налягане. "
        "Нормалната телесна температура е между тридесет и шест и тридесет и седем градуса. Пулсът се отчита "
        "за една минута. При здрав възрастен човек в покой той е от шестдесет до осемдесет удара. Ако ударите "
        "са неравномерни, това задължително се отбелязва, а лекарят се уведомява веднага. Маншетът се поставя "
        "над лакътната гънка. Всички измервания се нанасят в температурния лист с дата и час."));
    return page;
}

void TestPageCheck::goodPageHasNoProblems()
{
    QCOMPARE(PageCheck::problemsOf(pageOfWords(150), QSize(1000, 1400), {}), QStringList());
}

void TestPageCheck::unclearPageIsReported()
{
    const QStringList problems = PageCheck::problemsOf(pageOfWords(150, 45), QSize(1000, 1400), {});
    QCOMPARE(problems.size(), 1);
    QVERIFY(problems.first().contains(QStringLiteral("се чете трудно")));
}

void TestPageCheck::pageWithoutTextIsAskedAbout()
{
    const QSize size(1000, 1400);
    // Съвсем размазаният лист изглежда като празен - затова се пита.
    QCOMPARE(PageCheck::problemsOf({}, size, {}).size(), 1);
    QCOMPARE(PageCheck::problemsOf({word(QStringLiteral("|"), QRect(5, 5, 4, 60), 0, 90)}, size, {}).size(), 1);
    QCOMPARE(PageCheck::problemsOf({word(QStringLiteral("гьз"), QRect(50, 50, 40, 20), 0, 35)}, size, {}).size(), 1);
    // Ясен номер на страница стига: снимката не е размазана.
    QCOMPARE(PageCheck::problemsOf({word(QStringLiteral("41"), QRect(490, 1350, 30, 20), 0, 93)}, size, {}), QStringList());
}

void TestPageCheck::cutEdgeIsReported()
{
    const QStringList problems = PageCheck::problemsOf(pageOfWords(2), QSize(1000, 1400), {});
    QCOMPARE(problems.size(), 1);
    QVERIFY(problems.first().contains(QStringLiteral("отрязан отляво")));
}

void TestPageCheck::missedTextIsReported()
{
    InkLook ink;
    ink.cells = 200;
    ink.unread = 0.4;   // 40% от тъмните места са извън прочетените думи...
    ink.textLike = 0.9; // ...и са подредени на редове
    const QStringList problems = PageCheck::problemsOf(pageOfWords(150), QSize(1000, 1400), ink);
    QCOMPARE(problems.size(), 1);
    QVERIFY(problems.first().contains(QStringLiteral("Част от текста")));
}

// Отблясък: на няколко реда думите в средата ги няма.
void TestPageCheck::gapInTheMiddleIsReported()
{
    const auto withGapOn = [](int rows) {
        QList<OcrWord> words = pageOfWords(150);
        words.removeIf([rows](const OcrWord &w) { return w.line < rows && w.box.left() > 150 && w.box.left() < 500; });
        return PageCheck::problemsOf(words, QSize(1000, 1400), {});
    };
    QCOMPARE(withGapOn(2), QStringList()); // напр. заглавие и номер на страница
    QCOMPARE(withGapOn(4).size(), 1);
    QVERIFY(withGapOn(4).first().contains(QStringLiteral("отблясък")));
}

void TestPageCheck::manyDoubtfulWordsAreReported()
{
    QList<OcrWord> words = pageOfWords(150); // 100 думи
    for (int i = 0; i < 14; ++i)
        words[i].doubtful = true;
    QCOMPARE(PageCheck::problemsOf(words, QSize(1000, 1400), {}), QStringList()); // толкова се решават с въпроси
    words[14].doubtful = true;
    const QStringList problems = PageCheck::problemsOf(words, QSize(1000, 1400), {});
    QCOMPARE(problems.size(), 1);
    QVERIFY(problems.first().contains(QStringLiteral("15 от 100")));
}

void TestPageCheck::inkOutsideWordsIsMissedText()
{
    // На листа има 30 реда "текст", а програмата е прочела само първите 10.
    QImage page(1000, 1400, QImage::Format_RGB32);
    page.fill(Qt::white);
    QPainter painter(&page);
    QList<OcrWord> read;
    for (int line = 0; line < 30; ++line) {
        for (int x = 100; x < 900; x += 12)
            painter.fillRect(x, 100 + line * 40, 5, 20, Qt::black); // черти колкото букви
        if (line < 10)
            read << word(QStringLiteral("текст"), QRect(100, 100 + line * 40, 800, 20), line);
    }
    painter.end();
    QVERIFY(PageCheck::inkLook(page, read).missedText());
    for (int line = 10; line < 30; ++line)
        read << word(QStringLiteral("текст"), QRect(100, 100 + line * 40, 800, 20), line);
    QVERIFY(!PageCheck::inkLook(page, read).missedText());
}

void TestPageCheck::pictureIsNotMissedText()
{
    QImage page(1000, 1400, QImage::Format_RGB32);
    page.fill(Qt::white);
    QPainter painter(&page);
    QRandomGenerator random(7);
    for (int i = 0; i < 160; ++i) {
        const int gray = random.bounded(200);
        painter.setPen(QPen(QColor(gray, gray, gray), 3));
        painter.drawEllipse(QPoint(random.bounded(150, 850), random.bounded(200, 1200)), random.bounded(10, 90), random.bounded(10, 90));
    }
    painter.end();
    const InkLook look = PageCheck::inkLook(page, {});
    QVERIFY(look.cells > 60);
    QVERIFY(!look.missedText());
}

void TestPageCheck::turnsUpsideDownPage()
{
    if (Ocr::findTesseract().isEmpty())
        QSKIP("Tesseract не е инсталиран.");
    const QImage page = drawnPage().transformed(QTransform().rotate(180));
    const PageReading reading = PageCheck::read(page);
    QVERIFY2(reading.error.isEmpty(), qPrintable(reading.error));
    QCOMPARE(reading.rotated, 180);
    QCOMPARE(reading.problems, QStringList());
    QCOMPARE(reading.words.first().text, QStringLiteral("Медицинската"));
}

void TestPageCheck::readsPageWithShadow()
{
    if (Ocr::findTesseract().isEmpty())
        QSKIP("Tesseract не е инсталиран.");
    // Силна сянка върху дясната половина: една граница тъмно/светло не стига.
    QImage page = drawnPage();
    for (int y = 0; y < page.height(); ++y) {
        QRgb *row = reinterpret_cast<QRgb *>(page.scanLine(y));
        for (int x = 0; x < page.width(); ++x) {
            const double light = x < page.width() / 2 ? 1.0 : 0.30;
            const int value = int((60 + qGray(row[x]) * 0.70) * light);
            row[x] = qRgb(value, value, value);
        }
    }
    const PageReading reading = PageCheck::read(page);
    QStringList texts;
    for (const OcrWord &w : reading.words)
        texts << w.text;
    const QString text = texts.join(QLatin1Char(' '));
    QVERIFY2(text.contains(QStringLiteral("данните в досието")) && text.contains(QStringLiteral("температурния лист")), qPrintable(text));
}

QTEST_MAIN(TestPageCheck)
#include "tst_pagecheck.moc"
