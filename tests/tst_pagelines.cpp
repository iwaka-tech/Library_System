// Тестове за изтриването на рамките и редовете от точки. "Буквите" са
// правоъгълничета, защото не е важно какво пише, а дали мястото е пипнато.

#include "pagelines.h"

#include <QPainter>
#include <QtTest>

class TestPageLines : public QObject
{
    Q_OBJECT

private slots:
    void linesAreErased_data();
    void linesAreErased();
    void lettersNextToLinesStay();
    void pageWithoutLinesIsNotTouched_data();
    void pageWithoutLinesIsNotTouched();
    void saysWhereTheLinesWere();

private:
    static QImage pageWithText();
    static int darkest(const QImage &image, const QRect &area);
};

const QSize kPage(760, 1080); // буквите на такъв лист са високи около 15 точки
const QColor kInk(40, 40, 40);

// Редове от "букви" 7 x 12 точки в горната половина на листа.
QImage TestPageLines::pageWithText()
{
    QImage page(kPage, QImage::Format_Grayscale8);
    page.fill(245);
    QPainter painter(&page);
    for (int y = 100; y < 500; y += 25)
        for (int x = 80; x < 680; x += 10)
            if (x / 10 % 8 != 0) // след всяка седма буква има интервал
                painter.fillRect(x, y, 7, 12, kInk);
    return page;
}

int TestPageLines::darkest(const QImage &image, const QRect &area)
{
    int result = 255;
    for (int y = area.top(); y <= area.bottom(); ++y)
        for (int x = area.left(); x <= area.right(); ++x)
            result = std::min(result, qGray(image.pixel(x, y)));
    return result;
}

void TestPageLines::linesAreErased_data()
{
    using Draw = std::function<void(QPainter *)>;
    QTest::addColumn<Draw>("draw");
    const auto table = [](QPainter *painter) { // 4 колони и 5 реда
        for (int x = 100; x <= 660; x += 140)
            painter->drawLine(x, 600, x, 850);
        for (int y = 600; y <= 850; y += 50)
            painter->drawLine(100, y, 660, y);
    };
    QTest::newRow("таблица") << Draw(table);
    QTest::newRow("таблица на крив лист") << Draw([table](QPainter *painter) {
        painter->translate(380, 725);
        painter->rotate(3);
        painter->translate(-380, -725);
        table(painter);
    });
    QTest::newRow("дебела черта") << Draw([](QPainter *painter) { painter->fillRect(100, 700, 560, 4, kInk); });
    QTest::newRow("точки в съдържание") << Draw([](QPainter *painter) {
        for (int x = 200; x < 640; x += 6)
            painter->fillRect(x, 700, 2, 2, kInk);
    });
}

void TestPageLines::linesAreErased()
{
    QFETCH(std::function<void(QPainter *)>, draw);
    QImage page = pageWithText();
    const QImage before = page;
    QPainter painter(&page);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(kInk, 2));
    draw(&painter);
    painter.end();
    const QRect lower(0, 540, kPage.width(), kPage.height() - 540);
    QVERIFY(darkest(page, lower) < 60);

    const QImage clean = PageLines::erased(page);
    QVERIFY2(darkest(clean, lower) > 200, qPrintable(QString::number(darkest(clean, lower))));
    for (int y = lower.top(); y <= lower.bottom(); ++y)
        for (int x = 0; x < kPage.width(); ++x)
            QVERIFY(qGray(clean.pixel(x, y)) <= 245); // замазано е с цвета на хартията, а не с чисто бяло
    QCOMPARE(clean.copy(0, 0, kPage.width(), 540), before.copy(0, 0, kPage.width(), 540)); // текстът горе е същият
}

// Подчертан текст: опашките на "р" и "у" пресичат чертата, а другите букви
// опират в нея. Изчезва само чертата.
void TestPageLines::lettersNextToLinesStay()
{
    QImage page = pageWithText();
    QPainter painter(&page);
    painter.fillRect(100, 700, 400, 2, kInk);
    for (int x = 110; x < 470; x += 30) {
        painter.fillRect(x, 690, 3, 18, kInk);      // пресича я
        painter.fillRect(x + 15, 688, 7, 12, kInk); // опира в нея
    }
    painter.end();
    const QImage clean = PageLines::erased(page);
    for (int x = 110; x < 470; x += 30) {
        QVERIFY(darkest(clean, QRect(x, 690, 3, 8)) < 60);
        QVERIFY(darkest(clean, QRect(x, 704, 3, 4)) < 60);
        QVERIFY(darkest(clean, QRect(x + 15, 688, 7, 10)) < 60);
        QVERIFY(darkest(clean, QRect(x + 5, 700, 8, 2)) > 200);
    }
}

void TestPageLines::pageWithoutLinesIsNotTouched_data()
{
    using Draw = std::function<void(QPainter *)>;
    QTest::addColumn<Draw>("draw");
    QTest::newRow("само текст") << Draw([](QPainter *) {});
    QTest::newRow("многоточие и тире") << Draw([](QPainter *painter) {
        for (int x : {300, 306, 312})
            painter->fillRect(x, 700, 2, 2, kInk);
        painter->fillRect(400, 700, 40, 1, kInk);
    });
    QTest::newRow("наклонена линия от графика") << Draw([](QPainter *painter) {
        painter->setPen(QPen(kInk, 3));
        painter->drawLine(100, 800, 500, 860);
    });
    QTest::newRow("едра буква на корица") << Draw([](QPainter *painter) { // "Т", висока колкото 9 реда
        painter->fillRect(300, 600, 120, 8, kInk);
        painter->fillRect(350, 600, 20, 140, kInk);
    });
    QTest::newRow("тънката черта на едра буква") << Draw([](QPainter *painter) { // "Н"
        painter->fillRect(300, 600, 12, 110, kInk);
        painter->fillRect(376, 600, 12, 110, kInk);
        painter->fillRect(312, 653, 64, 4, kInk);
    });
    // Дупките на "о" и "а" са ниски петна на една височина - като ред от точки.
    QTest::newRow("светли букви върху тъмно") << Draw([](QPainter *painter) {
        painter->fillRect(100, 690, 500, 34, kInk);
        for (int x = 120; x < 560; x += 14) {
            painter->fillRect(x, 700, 10, 14, QColor(245, 245, 245));
            painter->fillRect(x + 3, 705, 4, 4, kInk);
        }
    });
    QTest::newRow("плътна лента") << Draw([](QPainter *painter) { painter->fillRect(80, 700, 600, 20, kInk); });
    QTest::newRow("плътна картинка") << Draw([](QPainter *painter) { painter->fillRect(100, 600, 500, 300, kInk); });
    // Точките под буквите не са на една височина, нито една до друга.
    QTest::newRow("прашинки") << Draw([](QPainter *painter) {
        for (int i = 0; i < 40; ++i)
            painter->fillRect(100 + i * 14, 600 + i * 37 % 90, 2, 2, kInk);
    });
}

void TestPageLines::pageWithoutLinesIsNotTouched()
{
    QFETCH(std::function<void(QPainter *)>, draw);
    QImage page = pageWithText();
    QPainter painter(&page);
    draw(&painter);
    painter.end();
    QList<QRect> lines;
    QCOMPARE(PageLines::erased(page, &lines), page);
    QCOMPARE(lines, QList<QRect>());
}

void TestPageLines::saysWhereTheLinesWere()
{
    QImage page = pageWithText();
    QPainter painter(&page);
    for (int row = 0; row < 3; ++row)
        for (int x = 200 + row * 50; x < 640; x += 6)
            painter.fillRect(x, 700 + row * 40, 2, 2, kInk);
    painter.fillRect(300, 850, 3, 150, kInk); // от рамка на таблица
    painter.end();
    QList<QRect> lines;
    PageLines::erased(page, &lines);
    std::sort(lines.begin(), lines.end(), [](const QRect &a, const QRect &b) { return a.top() < b.top(); });
    QCOMPARE(lines.size(), 4);
    for (int row = 0; row < 3; ++row) {
        QCOMPARE(lines[row].top(), 700 + row * 40);
        QCOMPARE(lines[row].left(), 200 + row * 50);
        QVERIFY(lines[row].right() > 630);
    }
    QCOMPARE(lines[3], QRect(300, 850, 3, 150));
}

QTEST_GUILESS_MAIN(TestPageLines)
#include "tst_pagelines.moc"
