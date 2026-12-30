// Тестове за закритите думи: петно, разлято кафе и отблясък върху реда.
// Страницата е нарисувана: "буквите" са прости, а важно е какво има между думите.

#include "hiddentext.h"

#include <QLinearGradient>
#include <QPainter>
#include <QtTest>

#include <functional>

using Draw = std::function<void(QPainter *, const QRect &place)>;

class TestHiddenText : public QObject
{
    Q_OBJECT

private slots:
    void placeInTheLineIsChecked_data();
    void placeInTheLineIsChecked();
    void blotOnWordMarksTheWord_data();
    void blotOnWordMarksTheWord();
    void blotBetweenWordsBelongsToBoth();
    void blotReadAsSignIsHiddenText();
    void wordItselfIsNotBlot_data();
    void wordItselfIsNotBlot();
    void blotAwayFromTextIsIgnored();
    void textKeepsItsOrder();
    void emptyPageIsLeftAlone();

private:
    static QImage page(QList<OcrWord> *words, int paper = 200);
    static QRect drawWord(QPainter *painter, int x, int y, int letters);
    static QString lineOf(const QList<OcrWord> &words, int line);
};

namespace {

const QColor kInk(50, 50, 50);
constexpr int kLetter = 16; // височината на буквите
constexpr int kWord = 4 * 11 - 3, kStep = 60; // ширината на думата и разстоянието до следващата

QRect placeOf(int line, int number)
{
    return QRect(80 + number * kStep, 60 + line * 32, kWord, kLetter);
}

} // namespace

// Буквите са като "П": две черти 2 точки и една отгоре, а между тях - хартия.
QRect TestHiddenText::drawWord(QPainter *painter, int x, int y, int letters)
{
    for (int i = 0; i < letters; ++i) {
        painter->fillRect(x + i * 11, y, 8, 2, kInk);
        painter->fillRect(x + i * 11, y, 2, kLetter, kInk);
        painter->fillRect(x + i * 11 + 6, y, 2, kLetter, kInk);
    }
    return QRect(x, y, letters * 11 - 3, kLetter);
}

// 5 реда по 8 думи: "а0 а1 … а7", "б0 б1 …".
QImage TestHiddenText::page(QList<OcrWord> *words, int paper)
{
    QImage image(640, 300, QImage::Format_Grayscale8);
    image.fill(paper);
    QPainter painter(&image);
    for (int line = 0; line < 5; ++line) {
        for (int i = 0; i < 8; ++i) {
            OcrWord word;
            word.text = QStringLiteral("абвгд").mid(line, 1) + QString::number(i);
            word.confidence = 95;
            word.box = drawWord(&painter, placeOf(line, i).left(), placeOf(line, i).top(), 4);
            word.line = line;
            *words << word;
        }
    }
    return image;
}

// Редът като текст: "_" е закрито място, а "!" след дума - че и тя е закрита.
QString TestHiddenText::lineOf(const QList<OcrWord> &words, int line)
{
    QStringList texts;
    for (const OcrWord &word : words) {
        if (word.line == line)
            texts << (word.text.isEmpty() ? QStringLiteral("_") : word.text) + (word.covered ? QStringLiteral("!") : QString());
    }
    return texts.join(QLatin1Char(' '));
}

void TestHiddenText::placeInTheLineIsChecked_data()
{
    QTest::addColumn<int>("missing"); // коя дума от третия ред не е прочетена
    QTest::addColumn<int>("paper");
    QTest::addColumn<Draw>("draw");
    QTest::addColumn<bool>("isHidden");
    const auto spot = [](int gray, int around) {
        return Draw([gray, around](QPainter *p, const QRect &place) {
            p->setBrush(QColor(gray, gray, gray));
            p->drawEllipse(place.adjusted(-around, -around, around, around));
        });
    };
    QTest::newRow("мастилено петно") << 3 << 200 << spot(45, 4) << true;
    QTest::newRow("кафе") << 3 << 200 << spot(150, 4) << true;
    QTest::newRow("отблясък") << 3 << 200 << spot(255, 6) << true;
    QTest::newRow("голям отблясък") << 3 << 200 << spot(255, 15) << true;
    QTest::newRow("петно в края на реда") << 7 << 200 << spot(45, 4) << true;
    QTest::newRow("отблясък в края на реда") << 7 << 200 << spot(255, 6) << true;
    QTest::newRow("петно в началото на реда") << 0 << 200 << spot(45, 4) << true;
    QTest::newRow("петно до буквите от горния ред") << 7 << 200 << Draw([](QPainter *p, const QRect &place) {
        p->setBrush(kInk);
        p->drawEllipse(place.adjusted(-4, -16, 4, 4));
        p->drawRect(place.left() + 18, place.top() - 32, 6, 40);
    }) << true;

    QTest::newRow("нищо") << 3 << 200 << Draw([](QPainter *, const QRect &) {}) << false;
    QTest::newRow("тире") << 3 << 200 << Draw([](QPainter *p, const QRect &place) { p->fillRect(place.adjusted(4, 8, -4, -6), kInk); }) << false;
    QTest::newRow("точка от списък") << 3 << 200 << Draw([](QPainter *p, const QRect &place) {
        p->setBrush(kInk);
        p->drawEllipse(QRect(place.center() - QPoint(5, 5), QSize(11, 11)));
    }) << false;
    QTest::newRow("пресветена снимка") << 3 << 255 << spot(255, 6) << false; // цялата хартия е бяла
    QTest::newRow("картинка до текста") << 7 << 200 << Draw([](QPainter *p, const QRect &place) { p->fillRect(place.left(), 20, 50, 240, QColor(90, 90, 90)); }) << false;
    QTest::newRow("сянка") << 7 << 200 << Draw([](QPainter *p, const QRect &place) {
        p->setCompositionMode(QPainter::CompositionMode_Multiply);
        p->fillRect(place.left() - 4, 0, 200, 300, QColor(150, 150, 150));
    }) << false;
    QTest::newRow("сянка от средата на реда") << 3 << 200 << Draw([](QPainter *p, const QRect &place) {
        p->setCompositionMode(QPainter::CompositionMode_Multiply);
        p->fillRect(place.left() - 4, 0, 500, 300, QColor(150, 150, 150));
    }) << false;
    QTest::newRow("листът потъмнява към края") << 7 << 200 << Draw([](QPainter *p, const QRect &) {
        QLinearGradient light(0, 0, 640, 0);
        light.setColorAt(0, Qt::white);
        light.setColorAt(1, QColor(120, 120, 120));
        p->setCompositionMode(QPainter::CompositionMode_Multiply);
        p->fillRect(0, 0, 640, 300, light);
    }) << false;
    QTest::newRow("ред със светли букви върху тъмно") << 3 << 200 << Draw([](QPainter *p, const QRect &place) {
        p->setCompositionMode(QPainter::CompositionMode_Difference);
        p->fillRect(60, place.top() - 6, 520, place.height() + 12, QColor(200, 200, 200));
    }) << false;
}

void TestHiddenText::placeInTheLineIsChecked()
{
    QFETCH(int, missing);
    QFETCH(int, paper);
    QFETCH(Draw, draw);
    QFETCH(bool, isHidden);
    QList<OcrWord> words;
    QImage image = page(&words, paper);
    const QRect place = placeOf(2, missing);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.fillRect(place, QColor(paper, paper, paper)); // там дума не се вижда
    painter.setPen(Qt::NoPen);
    draw(&painter, place);
    painter.end();
    words.removeAt(2 * 8 + missing);

    HiddenText::mark(&words, image);
    QStringList expected;
    for (int i = 0; i < 8; ++i)
        expected << (i != missing ? QStringLiteral("в%1").arg(i) : QStringLiteral("_"));
    if (!isHidden)
        expected.removeAt(missing);
    QCOMPARE(lineOf(words, 2), expected.join(QLatin1Char(' ')));
    QCOMPARE(words.size(), isHidden ? 40 : 39); // на другите редове нищо не се променя
    if (isHidden) {
        const OcrWord &hidden = words.at(2 * 8 + missing);
        QVERIFY(hidden.skipped);
        QVERIFY(hidden.box.adjusted(-2, 0, 2, 0).contains(place)); // човекът вижда цялото място
    }
}

void TestHiddenText::blotOnWordMarksTheWord_data()
{
    QTest::addColumn<QRect>("read"); // рамката, която дава Tesseract за в3
    QTest::addColumn<QRect>("blot");
    QTest::addColumn<int>("gone"); // толкова думи след нея също са закрити
    QTest::addColumn<QString>("expected");
    const QRect place = placeOf(2, 3);
    const QRect half = place.adjusted(0, 0, -place.width() / 2, 0), rest(half.topRight(), place.bottomRight());
    QTest::newRow("втората половина") << half << rest.adjusted(0, -3, 4, 3) << 0 << "в0 в1 в2 в3! в4 в5 в6 в7";
    QTest::newRow("дълго петно") << half << QRect(rest.topLeft() - QPoint(0, 4), placeOf(2, 5).bottomRight() + QPoint(4, 4)) << 2 << "в0 в1 в2 в3! в6 в7";
    QTest::newRow("първата половина") << rest.adjusted(4, 0, 0, 0) << half.adjusted(-4, -3, 0, 3) << 0 << "в0 в1 в2 в3! в4 в5 в6 в7";
    // Tesseract често слага петното в рамката на думата.
    QTest::newRow("петното е в рамката") << place.adjusted(0, -3, 4, 3) << rest.adjusted(0, -3, 4, 3) << 0 << "в0 в1 в2 в3! в4 в5 в6 в7";
}

// Двата прочита ще са еднакви ("нама" от "намалява") - само петното издава, че
// думата може да не е цяла.
void TestHiddenText::blotOnWordMarksTheWord()
{
    QFETCH(QRect, read);
    QFETCH(QRect, blot);
    QFETCH(int, gone);
    QFETCH(QString, expected);
    QList<OcrWord> words;
    QImage image = page(&words);
    words[2 * 8 + 3].box = read;
    QPainter painter(&image);
    painter.fillRect(blot, QColor(200, 200, 200)); // под тънкия край на петното буквите също не се виждат
    painter.setPen(Qt::NoPen);
    painter.setBrush(kInk);
    painter.drawEllipse(blot);
    painter.end();
    words.remove(2 * 8 + 4, gone);
    HiddenText::mark(&words, image);
    QCOMPARE(lineOf(words, 2), expected);
    QCOMPARE(words.size(), 40 - gone);
    QVERIFY(words[2 * 8 + 3].box.adjusted(-2, 0, 2, 0).contains(placeOf(2, 3))); // показва се и закритото
}

void TestHiddenText::blotBetweenWordsBelongsToBoth()
{
    QList<OcrWord> words;
    QImage image = page(&words);
    const QRect left = placeOf(2, 2), right = placeOf(2, 4);
    QPainter painter(&image);
    painter.setPen(Qt::NoPen);
    painter.setBrush(kInk);
    painter.drawRoundedRect(QRect(left.right(), left.top() - 3, right.left() - left.right() + 1, kLetter + 6), 5, 5);
    painter.end();
    words.removeAt(2 * 8 + 3);
    HiddenText::mark(&words, image);
    QCOMPARE(lineOf(words, 2), QStringLiteral("в0 в1 в2! в4! в5 в6 в7"));
    QVERIFY((words[2 * 8 + 2].box & words[2 * 8 + 3].box).contains(placeOf(2, 3))); // по това се познава, че петното е едно
}

// Самото петно е прочетено като "#)" или "«". Това не е дума.
void TestHiddenText::blotReadAsSignIsHiddenText()
{
    QList<OcrWord> words;
    QImage image = page(&words);
    QPainter painter(&image);
    painter.setPen(Qt::NoPen);
    painter.setBrush(kInk);
    painter.drawEllipse(placeOf(2, 3).adjusted(-4, -4, 4, 4));
    painter.end();
    words[2 * 8 + 3].text = QStringLiteral("#)");
    words[2 * 8 + 3].box = placeOf(2, 3).adjusted(-4, -4, 4, 4);
    HiddenText::mark(&words, image);
    QCOMPARE(lineOf(words, 2), QStringLiteral("в0 в1 в2 _ в4 в5 в6 в7"));
    QVERIFY(words[2 * 8 + 3].skipped);
}

void TestHiddenText::wordItselfIsNotBlot_data()
{
    QTest::addColumn<QRect>("box");
    QTest::addColumn<Draw>("draw");
    QTest::newRow("едра цифра с дебела черта") << QRect(300, 60, 40, 90) << Draw([](QPainter *p, const QRect &box) {
        p->fillRect(box.left() + 12, box.top(), 17, box.height(), kInk);
        p->fillRect(box.left(), box.bottom() - 9, box.width(), 10, kInk);
    });
    // Снимката е размита и между чертите не е бяло, а сиво.
    QTest::newRow("слети дебели букви") << QRect(300, 60, 80, kLetter) << Draw([](QPainter *p, const QRect &box) {
        const QRect low = box.adjusted(0, 5, 0, 0); // само малки букви
        p->fillRect(low, QColor(105, 105, 105));
        for (int x = low.left(); x < low.right(); x += 8)
            p->fillRect(x, low.top(), 4, low.height(), kInk);
    });
    QTest::newRow("дълго тире") << QRect(300, 70, 24, 3) << Draw([](QPainter *p, const QRect &box) { p->fillRect(box, kInk); });
}

void TestHiddenText::wordItselfIsNotBlot()
{
    QFETCH(QRect, box);
    QFETCH(Draw, draw);
    QList<OcrWord> words;
    QImage image = page(&words);
    QPainter painter(&image);
    painter.fillRect(box.adjusted(-30, -10, 30, 10), QColor(200, 200, 200));
    draw(&painter, box);
    painter.end();
    words.removeIf([&box](const OcrWord &w) { return w.box.intersects(box.adjusted(-30, -10, 30, 10)); });
    OcrWord word;
    word.text = QStringLiteral("1");
    word.box = box;
    word.line = 9;
    words << word;
    const qsizetype before = words.size();
    HiddenText::mark(&words, image);
    QCOMPARE(words.size(), before);
    QCOMPARE(lineOf(words, 9), QStringLiteral("1"));
}

// Последният ред на абзаца е къс. Петното след него е на празно място.
void TestHiddenText::blotAwayFromTextIsIgnored()
{
    QList<OcrWord> words;
    QImage image = page(&words);
    const QRect place = placeOf(4, 6);
    QPainter painter(&image);
    painter.fillRect(QRect(placeOf(4, 4).topLeft(), placeOf(4, 7).bottomRight()), QColor(200, 200, 200));
    painter.setPen(Qt::NoPen);
    painter.setBrush(kInk);
    painter.drawEllipse(place.adjusted(-4, -4, 4, 4));
    painter.end();
    words.remove(4 * 8 + 4, 4);
    HiddenText::mark(&words, image);
    QCOMPARE(lineOf(words, 4), QStringLiteral("д0 д1 д2 д3"));
    QCOMPARE(words.size(), 36);
}

// Няколко закрити места на един ред и на различни редове.
void TestHiddenText::textKeepsItsOrder()
{
    QList<OcrWord> words;
    QImage image = page(&words);
    QPainter painter(&image);
    painter.setPen(Qt::NoPen);
    painter.setBrush(kInk);
    for (int i : {4 * 8 + 5, 2 * 8 + 6, 2 * 8 + 1, 0}) {
        painter.drawEllipse(words[i].box.adjusted(-4, -3, 4, 3));
        words.removeAt(i);
    }
    painter.end();
    HiddenText::mark(&words, image);
    QCOMPARE(lineOf(words, 0), QStringLiteral("_ а1 а2 а3 а4 а5 а6 а7"));
    QCOMPARE(lineOf(words, 2), QStringLiteral("в0 _ в2 в3 в4 в5 _ в7"));
    QCOMPARE(lineOf(words, 4), QStringLiteral("д0 д1 д2 д3 д4 _ д6 д7"));
    for (qsizetype i = 1; i < words.size(); ++i)
        QVERIFY(words[i - 1].line <= words[i].line);
}

void TestHiddenText::emptyPageIsLeftAlone()
{
    QImage image(300, 200, QImage::Format_Grayscale8);
    image.fill(200);
    QList<OcrWord> words;
    HiddenText::mark(&words, image);
    QVERIFY(words.isEmpty());
}

QTEST_MAIN(TestHiddenText)
#include "tst_hiddentext.moc"
