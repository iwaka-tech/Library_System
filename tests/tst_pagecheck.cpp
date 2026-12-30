// Тестове за проверките без интернет: размазана, обърната, празна или
// отрязана страница. Тестовете от turnsUpsideDownPage нататък четат с
// истинския Tesseract.

#include "ocrcompare.h"
#include "pagecheck.h"

#include <QPainter>
#include <QRandomGenerator>
#include <QStandardPaths>
#include <QtTest>

#include <algorithm>
#include <cmath>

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
    void linesInTheGapMeanNoGlare();
    void manyDoubtfulWordsAreReported();
    void inkOutsideWordsIsMissedText();
    void pictureIsNotMissedText();
    void smallLettersAskForCloserCamera();
    void turnsUpsideDownPage();
    void readsPageWithShadow();
    void readsPageOnDesk();
    void unreadablePlaceIsRemembered();
    void readsTableInFrame();
    void readsContentsWithDots();
    void coveredWordsAreNotForgotten();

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

// В съдържанието заглавието и номерът са далеч един от друг, но между тях има
// точки, а в таблицата - черта от рамката.
void TestPageCheck::linesInTheGapMeanNoGlare()
{
    QList<OcrWord> words;
    QList<QRect> dots;
    for (int line = 0; line < 10; ++line) {
        for (int i = 0; i < 2; ++i)
            words << word(QStringLiteral("глава"), QRect(100 + i * 100, 100 + line * 60, 80, 24), line);
        words << word(QStringLiteral("12"), QRect(850, 100 + line * 60, 30, 24), line);
        dots << QRect(300, 120 + line * 60, 530, 3);
    }
    QCOMPARE(PageCheck::problemsOf(words, QSize(1000, 1400), {}, dots), QStringList());
    QCOMPARE(PageCheck::problemsOf(words, QSize(1000, 1400), {}, dots.first(7)).size(), 1); // три реда са наистина празни
    QCOMPARE(PageCheck::problemsOf(words, QSize(1000, 1400), {}, dots.first(8)), QStringList());
    QCOMPARE(PageCheck::problemsOf(words, QSize(1000, 1400), {}, {QRect(500, 80, 3, 700)}), QStringList());
    QCOMPARE(PageCheck::problemsOf(words, QSize(1000, 1400), {}, {QRect(950, 80, 3, 700)}).size(), 1); // черта встрани не значи нищо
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

void TestPageCheck::smallLettersAskForCloserCamera()
{
    const QSize photo(1920, 1080);
    const auto wordsWith = [](int letterWidth) { // 28 реда по 6 думи от 5 букви
        QList<OcrWord> words;
        for (int line = 0; line < 28; ++line)
            for (int i = 0; i < 6; ++i)
                words << word(QStringLiteral("текст"), QRect(720 + i * 80, 170 + line * 25, 5 * letterWidth, 20), line);
        return words;
    };
    const QRect farSheet(660, 110, 600, 860), closeSheet(580, 0, 760, 1080);
    QVERIFY(PageCheck::isTooFar(wordsWith(8), photo, farSheet));
    QVERIFY(!PageCheck::isTooFar(wordsWith(12), photo, farSheet));          // чете се добре и така
    QVERIFY(!PageCheck::isTooFar(wordsWith(8), photo, closeSheet));         // по-близо няма накъде
    QVERIFY(!PageCheck::isTooFar(wordsWith(8).first(12), photo, farSheet)); // твърде малко думи

    // Масата не личи (бяла е): съди се по това каква част от кадъра е текстът.
    const QRect unknown(QPoint(), photo);
    QVERIFY(PageCheck::isTooFar(wordsWith(8), photo, unknown));
    QList<OcrWord> tallText = wordsWith(8);
    tallText << word(QStringLiteral("41"), QRect(950, 1020, 16, 9), 28);
    QVERIFY(!PageCheck::isTooFar(tallText, photo, unknown));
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

// Широк кадър на уеб камера: страницата е в средата, а отстрани е масата.
void TestPageCheck::readsPageOnDesk()
{
    QImage photo(1920, 1080, QImage::Format_RGB32);
    QPainter painter(&photo);
    for (int y = 0; y < photo.height(); ++y) { // дървесни шарки
        const int tone = int(95 + 14 * std::sin(y / 23.0) + 6 * std::sin(y / 5.0));
        painter.fillRect(0, y, photo.width(), 1, QColor(tone, tone, tone));
    }
    const QRect sheet(620, 2, 680, 1075);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.drawImage(sheet, drawnPage());
    painter.end();

    const PageReading reading = PageCheck::read(photo);
    QVERIFY2(reading.error.isEmpty(), qPrintable(reading.error));
    QCOMPARE(reading.problems, QStringList());
    QCOMPARE(reading.page, photo); // снимката на библиотекаря не се променя
    // Буквите са дребни, но листът вече е висок колкото кадъра. Програмата го
    // знае само ако наистина е намерила листа.
    QVERIFY(!reading.tooFar);
    const int found = int(std::count_if(reading.words.begin(), reading.words.end(), [](const OcrWord &w) { return w.confidence > 50; }));
    QVERIFY2(found >= 85, qPrintable(QStringLiteral("Прочетени са %1 от 88 думи").arg(found)));
    // Местата са в цялата снимка, а не в изрязания лист.
    const QRect first = reading.words.first().box;
    QCOMPARE(reading.words.first().text, QStringLiteral("Медицинската"));
    QVERIFY2(std::abs(first.left() - (620 + 120 * 680 / 1240)) < 10, qPrintable(QString::number(first.left())));
    for (const OcrWord &w : reading.words) {
        QVERIFY2(sheet.contains(w.box), qPrintable(w.text));
        // Рамката е свита до буквите: в последната ѝ колона има мастило.
        int darkest = 255;
        for (int y = w.box.top(); y <= w.box.bottom(); ++y)
            darkest = std::min(darkest, qGray(photo.pixel(w.box.right(), y)));
        QVERIFY2(darkest < 200, qPrintable(w.text));
    }
}

// Без махане на рамката Tesseract взема таблицата за картинка и я прескача.
// Знаците не са текст, но програмата не ги подминава: оставя места, за които ще
// реши второто четене. Колкото и да са, снимката не става лоша заради тях.
void TestPageCheck::unreadablePlaceIsRemembered()
{
    if (Ocr::findTesseract().isEmpty())
        QSKIP("Tesseract не е инсталиран.");
    QImage page = drawnPage();
    QList<QRect> signs;
    QPainter painter(&page);
    for (int i = 0; i < 63; ++i) {
        const QRect sign(130 + i % 7 * 145, 700 + i / 7 * 110, 86, 22);
        for (int x = sign.left(); x < sign.right(); x += 32)
            painter.fillRect(x, sign.top(), 22, sign.height(), Qt::black);
        signs << sign;
    }
    painter.end();
    const PageReading reading = PageCheck::read(page);
    QCOMPARE(reading.problems, QStringList());
    for (const QRect &sign : std::as_const(signs)) {
        const auto word = std::find_if(reading.words.begin(), reading.words.end(), [&sign](const OcrWord &w) { return w.box.contains(sign.center()); });
        QVERIFY(word != reading.words.end() && word->skipped);
    }
}

void TestPageCheck::readsTableInFrame()
{
    if (Ocr::findTesseract().isEmpty())
        QSKIP("Tesseract не е инсталиран.");
    QImage page = drawnPage();
    const QStringList rows{QStringLiteral("Възраст Енергия Вода"), QStringLiteral("кърмаче 800 750"), QStringLiteral("дете 1500 1600"),
                           QStringLiteral("ученик 2300 2100"), QStringLiteral("възрастен 2600 2500")};
    QPainter painter(&page);
    QFont font(QStringLiteral("Times New Roman"));
    font.setPixelSize(32);
    painter.setFont(font);
    painter.setPen(QPen(Qt::black, 3));
    const int top = 1100;
    for (int row = 0; row < rows.size(); ++row) {
        const QStringList cells = rows[row].split(QLatin1Char(' '));
        for (int column = 0; column < cells.size(); ++column) {
            const QRect cell(120 + column * 330, top + row * 70, 330, 70);
            painter.drawRect(cell);
            painter.drawText(cell.adjusted(20, 0, 0, 0), Qt::AlignVCenter, cells[column]);
        }
    }
    painter.end();

    const PageReading reading = PageCheck::read(page);
    QVERIFY2(reading.problems.isEmpty(), qPrintable(reading.problems.join(QLatin1Char(' '))));
    QStringList inTable;
    for (const OcrWord &w : reading.words) {
        if (w.box.top() > top)
            inTable << w.text;
    }
    QStringList expected = rows.join(QLatin1Char(' ')).split(QLatin1Char(' '));
    std::sort(inTable.begin(), inTable.end()); // може да е прочетена и колона по колона
    std::sort(expected.begin(), expected.end());
    QCOMPARE(inTable, expected);
}

// Точките не бива да станат букви, а празното между думите - отблясък.
void TestPageCheck::readsContentsWithDots()
{
    if (Ocr::findTesseract().isEmpty())
        QSKIP("Tesseract не е инсталиран.");
    QImage page(1240, 1754, QImage::Format_RGB32);
    page.fill(Qt::white);
    const QStringList titles{QStringLiteral("Въведение"), QStringLiteral("Приемане на пациент"), QStringLiteral("Хигиена на ръцете"),
                             QStringLiteral("Инжекции и вливания"), QStringLiteral("Първа помощ"), QStringLiteral("Хранене на болния"),
                             QStringLiteral("Лекарства"), QStringLiteral("Изследвания"), QStringLiteral("Грижи у дома")};
    QStringList expected;
    QPainter painter(&page);
    QFont font(QStringLiteral("Times New Roman"));
    font.setPixelSize(34);
    painter.setFont(font);
    for (int row = 0; row < titles.size(); ++row) {
        const QRect line(120, 200 + row * 80, 1000, 50);
        const QString number = QString::number(12 + row * 17);
        painter.drawText(line, Qt::AlignLeft, titles[row]);
        painter.drawText(line, Qt::AlignRight, number);
        const QString dots(80, QLatin1Char('.'));
        painter.drawText(line.adjusted(400, 0, -80, 0), Qt::AlignLeft, dots);
        expected << titles[row].split(QLatin1Char(' ')) << number;
    }
    painter.end();
    std::sort(expected.begin(), expected.end());
    QImage onDesk(1640, 1960, QImage::Format_RGB32); // тук листът не започва от ъгъла на снимката
    onDesk.fill(QColor(95, 95, 95));
    QPainter(&onDesk).drawImage(200, 120, page);

    for (const QImage &photo : {page, onDesk}) {
        const PageReading reading = PageCheck::read(photo);
        QCOMPARE(reading.problems, QStringList());
        QStringList texts;
        for (const OcrWord &w : reading.words)
            texts << w.text;
        std::sort(texts.begin(), texts.end());
        QCOMPARE(texts, expected);
    }
}

// Петно върху цяла дума, петно върху половин дума и отблясък. Каквото и да прочете
// Tesseract там, за всяко от трите места трябва да има въпрос.
void TestPageCheck::coveredWordsAreNotForgotten()
{
    if (Ocr::findTesseract().isEmpty())
        QSKIP("Tesseract не е инсталиран.");
    QImage page = drawnPage();
    QPainter painter(&page);
    QFont font(QStringLiteral("Times New Roman"));
    font.setPixelSize(34);
    painter.setFont(font);
    const QStringList lines{QStringLiteral("Лекарят преглежда |пациента| всяка сутрин и вечер"),
                            QStringLiteral("Сестрата записва темпера|турата| в картона му"),
                            QStringLiteral("Лекарствата се дават |веднага| след закуска")};
    QList<QRect> hidden;
    for (int i = 0; i < lines.size(); ++i) {
        const QPoint start(120, 1100 + i * 90);
        const QStringList parts = lines[i].split(QLatin1Char('|'));
        painter.drawText(start, parts.join(QString()));
        const QFontMetrics metrics(font);
        const int from = metrics.horizontalAdvance(parts[0]), to = metrics.horizontalAdvance(parts[0] + parts[1]);
        hidden << QRect(QPoint(start.x() + from, start.y() - metrics.xHeight()), QPoint(start.x() + to, start.y()));
    }
    painter.setCompositionMode(QPainter::CompositionMode_Multiply);
    painter.fillRect(page.rect(), QColor(215, 215, 215)); // хартията на снимката не е съвсем бяла
    painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
    painter.setPen(Qt::NoPen);
    for (int i = 0; i < hidden.size(); ++i) {
        painter.setBrush(i < 2 ? QColor(45, 45, 60) : QColor(255, 255, 255));
        painter.drawEllipse(hidden[i].adjusted(i == 1 ? 0 : -14, -16, 14, 16));
    }
    painter.end();

    const PageReading reading = PageCheck::read(page);
    QCOMPARE(reading.problems, QStringList());
    const CheckedText text = OcrCompare::alone(reading.words);
    for (const QRect &place : std::as_const(hidden)) {
        QVERIFY2(std::any_of(text.disputes.begin(), text.disputes.end(), [&place](const Dispute &d) { return d.box.contains(place.center()); }),
                 qPrintable(QStringLiteral("няма въпрос за мястото при y = %1").arg(place.top())));
    }
}

QTEST_MAIN(TestPageCheck)
#include "tst_pagecheck.moc"
