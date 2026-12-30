// Тестове за търсенето на текста, който Tesseract е подминал. "Буквите" са
// правоъгълничета: важно е кое място се намира, а не какво пише на него.

#include "skippedtext.h"

#include <QPainter>
#include <QRandomGenerator>
#include <QtTest>

#include <functional>

class TestSkippedText : public QObject
{
    Q_OBJECT

private slots:
    void findsWhatWasSkipped();
    void findsTextOnUnreadPage();
    void findsMergedLetters();
    void readsDarkLabel();
    void ignoresWhatIsNotText_data();
    void ignoresWhatIsNotText();
    void shortBoxIsExtended_data();
    void shortBoxIsExtended();
    void signIsNotReadWord_data();
    void signIsNotReadWord();
    void placeStopsAtReadWord();
    void halfReadWordIsCompleted_data();
    void halfReadWordIsCompleted();
    void wordAsideMeansFullerReading();
    void listShowsEachPlace();
    void insertKeepsReadingOrder_data();
    void insertKeepsReadingOrder();
    void insertedWordsKnowTheirLine();
    void unreadPlaceStaysWithoutText();
    void placesMayOverlap();
    void unreadRestIsNotLost();
    void signsBetweenWordsStay();

private:
    static QRect drawWord(QPainter *painter, int x, int y, int letters);
    static QImage pageOfWords(QList<OcrWord> *words);
};

using Draw = std::function<void(QPainter *)>;

namespace {

const QSize kPage(760, 1080);
const QColor kInk(40, 40, 40);
constexpr int kLetter = 14; // височината на буквите

OcrWord word(const QString &text, const QRect &box, int line)
{
    OcrWord w;
    w.text = text;
    w.confidence = 95;
    w.box = box;
    w.line = line;
    return w;
}

QStringList textsOf(const QList<OcrWord> &words)
{
    QStringList texts;
    for (const OcrWord &w : words)
        texts << w.text;
    return texts;
}

} // namespace

// Дума от няколко "букви" 9 x 14 точки. Връща точно къде е мастилото.
QRect TestSkippedText::drawWord(QPainter *painter, int x, int y, int letters)
{
    for (int i = 0; i < letters; ++i)
        painter->fillRect(x + i * 11, y, 9, kLetter, kInk);
    return QRect(x, y, letters * 11 - 2, kLetter);
}

// 12 реда по 8 думи. Всички са прочетени.
QImage TestSkippedText::pageOfWords(QList<OcrWord> *words)
{
    QImage page(kPage, QImage::Format_Grayscale8);
    page.fill(245);
    QPainter painter(&page);
    for (int line = 0; line < 12; ++line)
        for (int i = 0; i < 8; ++i)
            *words << word(QStringLiteral("текст"), drawWord(&painter, 90 + i * 64, 150 + line * 30, 5), line);
    return page;
}

void TestSkippedText::findsWhatWasSkipped()
{
    QList<OcrWord> words;
    QImage page = pageOfWords(&words);
    QPainter painter(&page);
    painter.setPen(QPen(kInk, 9));
    painter.drawRect(620, 60, 30, 50); // номерът на главата, много по-едър от текста
    const QRect number = drawWord(&painter, 370, 1000, 2);
    painter.end();
    // Tesseract е подминал цял ред и една дума насред друг ред.
    const QRect missedLine = words[4 * 8].box | words[4 * 8 + 7].box, missedWord = words[7 * 8 + 3].box;
    words.remove(7 * 8 + 3);
    words.remove(4 * 8, 8);

    const QList<OcrWord> before = words;
    const QList<QRect> places = SkippedText::find(page, &words);
    QCOMPARE(places, QList<QRect>({QRect(616, 56, 39, 59), missedLine, missedWord, number})); // както се чете
    for (qsizetype i = 0; i < words.size(); ++i)
        QCOMPARE(words[i].box, before[i].box);
}

void TestSkippedText::findsTextOnUnreadPage()
{
    QList<OcrWord> all, none;
    const QImage page = pageOfWords(&all);
    const QList<QRect> places = SkippedText::find(page, &none);
    QCOMPARE(places.size(), 12);
    QCOMPARE(places.first(), all.first().box | all[7].box);
}

// Дребните букви на размитата снимка се сливат и цялата дума е едно петно.
void TestSkippedText::findsMergedLetters()
{
    QList<OcrWord> words;
    QImage page = pageOfWords(&words);
    QPainter painter(&page);
    const QRect longWord = drawWord(&painter, 100, 600, 14);
    painter.fillRect(longWord.left(), longWord.bottom() - 2, longWord.width(), 2, kInk);
    painter.end();
    QCOMPARE(SkippedText::find(page, &words), QList<QRect>{longWord});
}

// Етикет с бели букви върху тъмно. Tesseract го взема за картинка.
void TestSkippedText::readsDarkLabel()
{
    QList<OcrWord> words;
    QImage page = pageOfWords(&words);
    const QRect label(90, 600, 180, 32), letters(110, 609, 14 * 10 - 3, kLetter);
    QPainter painter(&page);
    painter.fillRect(label, kInk);
    for (int x = letters.left(); x <= letters.right(); x += 10)
        painter.fillRect(x, letters.top(), 7, kLetter, QColor(240, 240, 240));
    painter.end();

    const QList<QRect> places = SkippedText::find(page, &words);
    QCOMPARE(places, QList<QRect>{label});
    // На листа за Tesseract буквите са тъмни, а полето е бяло и без черна рамка.
    QList<QRect> rows;
    const QImage list = SkippedText::listOf(page, places, &rows);
    const QRect inList = letters.translated(rows.first().topLeft() - label.topLeft());
    for (int y = 0; y < list.height(); ++y) {
        for (int x = 0; x < list.width(); ++x) {
            const bool ink = inList.contains(x, y) && (x - inList.left()) % 10 < 7;
            const int light = qGray(list.pixel(x, y));
            QVERIFY2(ink ? light < 90 : light > 230, qPrintable(QStringLiteral("(%1, %2): %3").arg(x).arg(y).arg(light)));
        }
    }
}

void TestSkippedText::ignoresWhatIsNotText_data()
{
    QTest::addColumn<Draw>("draw");
    QTest::newRow("само прочетеното") << Draw([](QPainter *) {});
    QTest::newRow("прашинки") << Draw([](QPainter *painter) {
        for (int i = 0; i < 60; ++i)
            painter->fillRect(60 + i * 11, 600 + i * 53 % 300, 3, 3, kInk);
    });
    // Хартията е тънка и отзад прозират буквите от другата страна.
    QTest::newRow("бледи букви") << Draw([](QPainter *painter) {
        for (int x = 100; x < 600; x += 11)
            painter->fillRect(x, 700, 8, kLetter, QColor(195, 195, 195));
    });
    QTest::newRow("снимка") << Draw([](QPainter *painter) {
        QRandomGenerator random(5);
        for (int y = 600; y < 850; y += 6) {
            for (int x = 100; x < 660; x += 6) {
                const int gray = random.bounded(40, 200);
                painter->fillRect(x, y, 6, 6, QColor(gray, gray, gray));
            }
        }
    });
    QTest::newRow("голяма фигура") << Draw([](QPainter *painter) {
        painter->setBrush(kInk);
        painter->drawEllipse(200, 600, 300, 200);
    });
    // Над сто отделни знака са чертеж или орнамент, а не подминат текст.
    QTest::newRow("чертеж от много знаци") << Draw([](QPainter *painter) {
        for (int y = 560; y < 860; y += 30)
            for (int x = 70; x < 680; x += 50)
                painter->fillRect(x, y, 10, kLetter, kInk);
    });
    // Съседната страница влиза в кадъра, но думите ѝ са отрязани.
    QTest::newRow("букви в края на снимката") << Draw([](QPainter *painter) {
        for (int y = 160; y < 500; y += 30)
            drawWord(painter, -5, y, 3);
    });
}

void TestSkippedText::ignoresWhatIsNotText()
{
    QFETCH(Draw, draw);
    QList<OcrWord> words;
    QImage page = pageOfWords(&words);
    QPainter painter(&page);
    draw(&painter);
    painter.end();
    QCOMPARE(SkippedText::find(page, &words), QList<QRect>());
}

void TestSkippedText::shortBoxIsExtended_data()
{
    QTest::addColumn<int>("left"); // с колко е по-къса рамката
    QTest::addColumn<int>("right");
    QTest::addColumn<bool>("readAgain");
    QTest::newRow("без ръба на последната буква") << 0 << 5 << false;
    QTest::newRow("без ръба на първата буква") << 5 << 0 << false;
    // Може само рамката да е къса, но може и буквата да не е прочетена.
    QTest::newRow("без първата буква") << 11 << 0 << true;
    QTest::newRow("без две букви накрая") << 0 << 22 << true;
    QTest::newRow("без първата и последната буква") << 11 << 11 << true;
}

// Рамката е по-къса от думата.
void TestSkippedText::shortBoxIsExtended()
{
    QFETCH(int, left);
    QFETCH(int, right);
    QFETCH(bool, readAgain);
    QList<OcrWord> words;
    const QImage page = pageOfWords(&words);
    const QRect whole = words[20].box;
    words[20].box.adjust(left, 0, -right, 0);
    QCOMPARE(SkippedText::find(page, &words), readAgain ? QList<QRect>{whole} : QList<QRect>());
    QCOMPARE(words[20].box, whole);
    QCOMPARE(words.size(), 12 * 8);
}

void TestSkippedText::signIsNotReadWord_data()
{
    QTest::addColumn<QRect>("sign"); // мястото спрямо думата, която Tesseract е подминал
    QTest::addColumn<bool>("isPart");
    QTest::newRow("точката на двоеточието след думата") << QRect(55, 11, 3, 3) << true;
    QTest::newRow("точка вътре в буква") << QRect(46, 5, 2, 2) << true;
    QTest::newRow("тире далеч от думата") << QRect(61, 6, 2, 2) << false;
}

// От "пъти:" е прочетено само ":". Думата пак е подмината.
void TestSkippedText::signIsNotReadWord()
{
    QFETCH(QRect, sign);
    QFETCH(bool, isPart);
    QList<OcrWord> words;
    QImage page = pageOfWords(&words);
    const QRect missed = words[20].box;
    sign.translate(missed.topLeft());
    QPainter painter(&page);
    painter.fillRect(sign, kInk);
    painter.end();
    words[20] = word(QStringLiteral(":"), sign, 2);
    const QList<OcrWord> before = words;
    QCOMPARE(SkippedText::find(page, &words), QList<QRect>{isPart ? missed | sign : missed});
    QCOMPARE(words.size(), isPart ? 95 : 96);
    if (!isPart)
        QCOMPARE(words[20].box, before[20].box);
}

// Между две подминати думи има прочетена. Местата са две, за да не се забрави
// нито едната.
void TestSkippedText::placeStopsAtReadWord()
{
    QList<OcrWord> words;
    QImage page = pageOfWords(&words);
    QPainter painter(&page);
    const QRect left = drawWord(&painter, 100, 600, 5), one(157, 600, 3, kLetter), right = drawWord(&painter, 164, 600, 5);
    painter.fillRect(one, kInk);
    painter.end();
    words << word(QStringLiteral("1"), one, 12);
    QCOMPARE(SkippedText::find(page, &words), QList<QRect>({left, right}));
    QCOMPARE(words.last().box, one);
}

void TestSkippedText::halfReadWordIsCompleted_data()
{
    QTest::addColumn<QString>("half");
    QTest::addColumn<bool>("sure"); // новата дума в речника ли е
    QTest::addColumn<QStringList>("found");
    QTest::addColumn<QStringList>("expected");
    QTest::addColumn<bool>("doubtful");
    QTest::newRow("по-пълна дума") << "есна" << true << QStringList{"телесна"} << QStringList{"телесна"} << false;
    QTest::newRow("няколко думи") << "есна" << false << QStringList{"и", "телесна"} << QStringList{"и", "телесна"} << false;
    QTest::newRow("същата дума") << "есна" << false << QStringList{"есна"} << QStringList{"есна"} << false; // само рамката е била къса
    QTest::newRow("друга дума") << "есна" << false << QStringList{"ecHa"} << QStringList{"есна"} << true;
    QTest::newRow("по-къса дума") << "есна" << true << QStringList{"на"} << QStringList{"есна"} << true;
    QTest::newRow("нищо") << "есна" << false << QStringList() << QStringList{"есна"} << false;
    QTest::newRow("няма такава дума") << "се" << false << QStringList{"сег"} << QStringList{"се"} << true; // ръбът на съседната буква
    QTest::newRow("съвсем друга дума") << "в" << true << QStringList{"BI"} << QStringList{"в"} << true;
}

void TestSkippedText::halfReadWordIsCompleted()
{
    QFETCH(QString, half);
    QFETCH(bool, sure);
    QFETCH(QStringList, found);
    QFETCH(QStringList, expected);
    QFETCH(bool, doubtful);
    const QRect place(200, 100, 60, kLetter);
    QList<OcrWord> words{word(QStringLiteral("Нормалната"), QRect(100, 100, 80, kLetter), 3), word(half, place.adjusted(3, 2, -3, -2), 3),
                         word(QStringLiteral("температура"), QRect(100, 130, 80, kLetter), 4)};
    QList<OcrWord> read;
    for (const QString &text : std::as_const(found)) {
        read << word(text, place, 0);
        read.last().sure = sure;
    }
    SkippedText::insert(&words, place, read);
    QCOMPARE(textsOf(words), QStringList("Нормалната") + expected + QStringList("температура"));
    for (qsizetype i = 0; i < words.size(); ++i) {
        const bool here = i > 0 && i + 1 < words.size();
        QCOMPARE(words[i].line, i + 1 < words.size() ? 3 : 4);
        QCOMPARE(words[i].doubtful, here && doubtful);
        QVERIFY(!words[i].skipped); // тук Tesseract е видял текст
    }
}

// В етикета Tesseract е видял само първата дума, и то с грешка. Новото четене
// вижда и нещо встрани от нея - взема се то, но ще го потвърди второто.
void TestSkippedText::wordAsideMeansFullerReading()
{
    QList<OcrWord> words{word(QStringLiteral("Примср"), QRect(204, 102, 50, 10), 3)};
    SkippedText::insert(&words, QRect(200, 100, 120, kLetter),
                        {word(QStringLiteral("Пример"), QRect(204, 102, 50, 10), 0), word(QStringLiteral("1"), QRect(290, 102, 8, 10), 0)});
    QCOMPARE(textsOf(words), QStringList({"Пример", "1"}));
    for (const OcrWord &w : std::as_const(words)) {
        QCOMPARE(w.line, 3);
        QVERIFY(w.doubtful && !w.skipped);
    }
}

void TestSkippedText::listShowsEachPlace()
{
    QImage page(kPage, QImage::Format_Grayscale8);
    page.fill(245);
    QPainter painter(&page);
    painter.fillRect(0, 500, kPage.width(), 580, QColor(150, 150, 150)); // сянка
    const QList<QRect> places{drawWord(&painter, 300, 100, 2), drawWord(&painter, 90, 700, 20), drawWord(&painter, 500, 900, 1)};
    painter.end();

    QList<QRect> rows;
    const QImage list = SkippedText::listOf(page, places, &rows);
    QCOMPARE(rows.size(), places.size());
    int bottom = 0;
    for (qsizetype i = 0; i < rows.size(); ++i) {
        const QRect &row = rows[i];
        QCOMPARE(row.size(), places[i].size());
        QVERIFY(row.top() > bottom + kLetter / 2 && list.rect().contains(row)); // един под друг, с празно между тях
        bottom = row.bottom();
        for (int x = 0; x < row.width(); ++x) { // буквите са на същите места, а хартията навсякъде е еднакво светла
            const bool ink = page.pixelColor(places[i].left() + x, places[i].center().y()) == kInk;
            const int light = qGray(list.pixel(row.left() + x, row.center().y()));
            QVERIFY2(ink ? light < 90 : light == 245, qPrintable(QStringLiteral("ред %1, точка %2: %3").arg(i).arg(x).arg(light)));
        }
        QCOMPARE(qGray(list.pixel(row.left() - 1, row.top() - 1)), 245);
    }
}

void TestSkippedText::insertKeepsReadingOrder_data()
{
    QTest::addColumn<QList<OcrWord>>("words");
    QTest::addColumn<QList<OcrWord>>("found"); // всяка дума е отделно място
    QTest::addColumn<QString>("expected");
    const auto at = [](const char *text, int x, int y, int line) { return word(QString::fromUtf8(text), QRect(x, y, 60, kLetter), line); };
    const QList<OcrWord> text{at("на", 100, 100, 0), at("часа", 260, 100, 0), at("Втори", 100, 130, 1), at("ред", 180, 130, 1)};

    QTest::newRow("насред реда") << text << QList<OcrWord>{at("6", 180, 100, 0)} << QStringLiteral("на 6 часа Втори ред");
    QTest::newRow("в края на реда") << text << QList<OcrWord>{at("точно", 340, 100, 0)} << QStringLiteral("на часа точно Втори ред");
    QTest::newRow("в началото на реда") << text << QList<OcrWord>{at("1.", 30, 130, 0)} << QStringLiteral("на часа 1. Втори ред");
    QTest::newRow("нов ред между два") << text << QList<OcrWord>{at("между", 100, 115, 0)} << QStringLiteral("на часа между Втори ред");
    QTest::newRow("над всичко") << text << QList<OcrWord>{at("5", 260, 30, 0)} << QStringLiteral("5 на часа Втори ред");
    QTest::newRow("под всичко") << text << QList<OcrWord>{at("41", 100, 900, 0)} << QStringLiteral("на часа Втори ред 41");
    // Последният ред на абзаца е къс и номерът на страницата не е точно под него.
    const QList<OcrWord> paragraph{at("Дълъг", 100, 100, 0), at("ред", 300, 100, 0), at("край.", 100, 130, 1)};
    QTest::newRow("номер под къс ред") << paragraph << QList<OcrWord>{at("41", 300, 900, 0)} << QStringLiteral("Дълъг ред край. 41");
    // Две колони: под лявата има място, преди да започне дясната.
    const QList<OcrWord> columns{at("ляво", 100, 100, 0), at("долу", 100, 130, 1), at("дясно", 400, 100, 2), at("горе", 400, 130, 3)};
    QTest::newRow("две колони") << columns << QList<OcrWord>{at("още", 100, 200, 0)} << QStringLiteral("ляво долу още дясно горе");
    QTest::newRow("в полето") << text << QList<OcrWord>{at("Важно!", 600, 130, 0)} << QStringLiteral("на часа Важно! Втори ред");
    QTest::newRow("празна страница") << QList<OcrWord>() << QList<OcrWord>{at("Глава", 100, 100, 0), at("1", 100, 300, 0)} << QStringLiteral("Глава 1");
    // Клетките се четат ред по ред, а не колона по колона.
    const QList<OcrWord> table{at("Лекарство", 100, 100, 0), at("Доза", 400, 100, 0), at("После", 100, 300, 1)};
    const QList<OcrWord> cells{at("A", 100, 150, 0), at("5", 400, 150, 0), at("B", 100, 200, 0), at("7", 400, 200, 0)};
    QTest::newRow("таблица") << table << cells << QStringLiteral("Лекарство Доза A 5 B 7 После");
    // Новият ред е над дума, която също е била подмината.
    QTest::newRow("над подмината дума") << text << QList<OcrWord>{at("нов", 100, 114, 0), at("1.", 30, 130, 0)}
                                        << QStringLiteral("на часа нов 1. Втори ред");
}

void TestSkippedText::insertKeepsReadingOrder()
{
    QFETCH(QList<OcrWord>, words);
    QFETCH(QList<OcrWord>, found);
    QFETCH(QString, expected);
    for (const OcrWord &w : std::as_const(found))
        SkippedText::insert(&words, w.box, {w});
    QCOMPARE(textsOf(words).join(QLatin1Char(' ')), expected);
}

// По номера на реда мрежата събира думите, а PDF файлът - текста.
void TestSkippedText::insertedWordsKnowTheirLine()
{
    QList<OcrWord> words{word(QStringLiteral("на"), QRect(100, 100, 40, kLetter), 3), word(QStringLiteral("часа"), QRect(200, 100, 60, kLetter), 3),
                         word(QStringLiteral("край"), QRect(100, 200, 60, kLetter), 7)};
    SkippedText::insert(&words, QRect(160, 100, 10, kLetter), {word(QStringLiteral("6"), QRect(160, 100, 10, kLetter), 0)});
    SkippedText::insert(&words, QRect(100, 150, 90, kLetter),
                        {word(QStringLiteral("нов"), QRect(100, 150, 40, kLetter), 0), word(QStringLiteral("ред"), QRect(150, 150, 40, kLetter), 0)});
    QCOMPARE(textsOf(words), QStringList({"на", "6", "часа", "нов", "ред", "край"}));
    QCOMPARE(words[1].line, 3);
    QVERIFY(words[1].skipped && !words[0].skipped);
    QCOMPARE(words[3].line, words[4].line);
    QVERIFY(words[3].line != 3 && words[3].line != 7);
    QCOMPARE(words[5].line, 7);
}

// Тук има текст, но и отделно не се чете. Да се знае - за него ще пита втори читател.
void TestSkippedText::unreadPlaceStaysWithoutText()
{
    QList<OcrWord> words{word(QStringLiteral("на"), QRect(100, 100, 40, kLetter), 3), word(QStringLiteral("часа"), QRect(200, 100, 60, kLetter), 3)};
    const QRect place(160, 98, 10, 17);
    SkippedText::insert(&words, place, {});
    QCOMPARE(textsOf(words), QStringList({"на", "", "часа"}));
    QCOMPARE(words[1].box, place);
    QCOMPARE(words[1].line, 3);
    QVERIFY(words[1].skipped);
}

// При чертеж местата се застъпват. Едното не бива да заменя другото.
void TestSkippedText::placesMayOverlap()
{
    QList<OcrWord> words;
    const QRect small(200, 100, 40, kLetter), big(100, 60, 300, 100);
    SkippedText::insert(&words, small, {word(QStringLiteral("12"), small, 0)});
    SkippedText::insert(&words, big, {word(QStringLiteral("12 cm"), big, 0)});
    QStringList texts = textsOf(words);
    texts.sort();
    QCOMPARE(texts, QStringList({"12", "12 cm"}));
}

// Подминати са цял ред и номерът под текста. Второто четене също не е пълно:
// вижда само първите три думи от реда, а от номера - нищо.
void TestSkippedText::unreadRestIsNotLost()
{
    QList<OcrWord> words;
    QImage page = pageOfWords(&words);
    QPainter painter(&page);
    const QRect number = drawWord(&painter, 370, 1000, 2);
    painter.end();
    const QList<OcrWord> line = words.sliced(4 * 8, 8);
    words.remove(4 * 8, 8);
    const auto read = [&](const QImage &list) {
        QList<QRect> rows;
        const QRect all = line.first().box | line.last().box;
        if (SkippedText::listOf(page, {all, number}, &rows) != list) // същият лист, какъвто очаква тестът
            return QList<OcrWord>();
        QList<OcrWord> found;
        for (int i = 0; i < 3; ++i)
            found << word(QStringLiteral("дума%1").arg(i + 1), line[i].box.translated(rows[0].topLeft() - all.topLeft()), 0);
        found << word(QStringLiteral("|"), rows[1], 1);                                 // черта, а не текст
        found << word(QStringLiteral("извън"), QRect(0, 0, 10, 5), 2);                  // не е на никое място
        return found;
    };
    SkippedText::complete(&words, page, read);

    QCOMPARE(words.size(), 11 * 8 + 3 + 2);
    const QList<OcrWord> added = words.sliced(4 * 8, 4);
    QCOMPARE(textsOf(added), QStringList({"дума1", "дума2", "дума3", ""}));
    for (int i = 0; i < 3; ++i)
        QCOMPARE(added[i].box, line[i].box);
    QCOMPARE(added[3].box, line[3].box | line[7].box); // останалите пет думи
    QCOMPARE(added[3].line, added[0].line);
    QCOMPARE(words.last().text, QString());
    QCOMPARE(words.last().box, number);
    QVERIFY(words.last().skipped);
}

// "30 : 2" без двоеточието значи друго. Чертата накрая е от рамката.
void TestSkippedText::signsBetweenWordsStay()
{
    QList<OcrWord> words;
    const QImage page = pageOfWords(&words);
    const QRect place = words.takeAt(20).box;
    const auto read = [&](const QImage &) {
        QList<QRect> rows;
        SkippedText::listOf(page, {place}, &rows);
        QList<OcrWord> found;
        int x = rows[0].left();
        for (const char *text : {"-", "30", ":", "2", "|"}) {
            found << word(QString::fromUtf8(text), QRect(x, rows[0].top(), 9, kLetter), 0);
            x += 11;
        }
        return found;
    };
    SkippedText::complete(&words, page, read);
    QCOMPARE(words.size(), 95 + 3); // без празни места за чертите в края
    QCOMPARE(textsOf(words.sliced(20, 3)), QStringList({"30", ":", "2"}));
    // До "30" остана нещо, голямо колкото буква. Може да е било "130".
    QVERIFY(words[20].doubtful && !words[21].doubtful);
    QCOMPARE(words[20].box | words[22].box, place);
}

QTEST_GUILESS_MAIN(TestSkippedText)
#include "tst_skippedtext.moc"
