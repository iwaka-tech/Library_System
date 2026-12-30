// Тестове за изрязването на листа от масата. Снимките се рисуват тук: "текстът"
// е от правоъгълничета, защото за намирането на листа не е важно какво пише.

#include "sheetfinder.h"

#include <QPainter>
#include <QtTest>

#include <cmath>

class TestSheetFinder : public QObject
{
    Q_OBJECT

private slots:
    void deskIsRemoved_data();
    void deskIsRemoved();
    void deskIsRemovedInDarkRoom();
    void darkCoverIsRemoved();
    void pageWithoutDeskStaysWhole_data();
    void pageWithoutDeskStaysWhole();
    void unclearDeskStaysWhole_data();
    void unclearDeskStaysWhole();
    void lettersOnDarkStripStay_data();
    void lettersOnDarkStripStay();
    void lettersInShadowStay_data();
    void lettersInShadowStay();
    void photoWithoutPageStaysWhole();

private:
    static QList<QRect> drawText(QPainter *painter, const QRect &area, const QColor &ink);
    static QImage photoOf(const QColor &desk, const QRect &sheet, double angle = 0);
    static bool isAt(const QRect &found, const QRect &expected);
    static bool keeps(const Sheet &sheet, const QImage &photo, const QList<QRect> &places);
    static int darkest(const QImage &image, const QRect &area);
};

const QSize kPhoto(1920, 1080); // уеб камера
const QColor kPaper(246, 246, 242), kInk(35, 35, 35);

// Редове от "букви" 6 x 10 точки. Връща къде е всеки ред.
QList<QRect> TestSheetFinder::drawText(QPainter *painter, const QRect &area, const QColor &ink)
{
    QList<QRect> lines;
    for (int y = area.top(); y + 10 <= area.bottom(); y += 28) {
        for (int x = area.left(); x + 6 <= area.right(); x += 9) {
            if ((x - area.left()) / 9 % 8 != 7) // след всяка седма буква има интервал
                painter->fillRect(x, y, 6, 10, ink);
        }
        lines << QRect(area.left(), y, area.width(), 10);
    }
    return lines;
}

// Лист с текст върху маса, завъртян около средата си.
QImage TestSheetFinder::photoOf(const QColor &desk, const QRect &sheet, double angle)
{
    QImage photo(kPhoto, QImage::Format_RGB32);
    photo.fill(desk);
    QPainter painter(&photo);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.translate(sheet.center());
    painter.rotate(angle);
    painter.translate(-sheet.center());
    painter.fillRect(sheet, kPaper);
    drawText(&painter, sheet.adjusted(70, 80, -70, -80), kInk);
    return photo;
}

// Ръбът на листа е размазан, затова до 6 точки разлика са без значение.
bool TestSheetFinder::isAt(const QRect &found, const QRect &expected)
{
    return std::abs(found.left() - expected.left()) <= 6 && std::abs(found.right() - expected.right()) <= 6
           && std::abs(found.top() - expected.top()) <= 6 && std::abs(found.bottom() - expected.bottom()) <= 6;
}

// Останали ли са тези места от снимката такива, каквито са били?
bool TestSheetFinder::keeps(const Sheet &sheet, const QImage &photo, const QList<QRect> &places)
{
    const QImage before = photo.convertToFormat(QImage::Format_Grayscale8);
    const QImage after = sheet.image.convertToFormat(QImage::Format_Grayscale8);
    return std::all_of(places.begin(), places.end(), [&](const QRect &place) {
        return sheet.box.contains(place) && after.copy(place.translated(-sheet.box.topLeft())) == before.copy(place);
    });
}

int TestSheetFinder::darkest(const QImage &image, const QRect &area)
{
    int result = 255;
    for (int y = area.top(); y <= area.bottom(); ++y)
        for (int x = area.left(); x <= area.right(); ++x)
            result = std::min(result, qGray(image.pixel(x, y)));
    return result;
}

void TestSheetFinder::deskIsRemoved_data()
{
    QTest::addColumn<QColor>("desk");
    QTest::addColumn<QRect>("sheet");
    QTest::addColumn<double>("angle");
    const QRect middle(640, 80, 640, 910), fullHeight(580, 0, 760, 1080);
    QTest::newRow("тъмна маса") << QColor(90, 60, 40) << middle << 0.0;
    QTest::newRow("светла маса") << QColor(200, 180, 150) << middle << 0.0;
    QTest::newRow("маса само отстрани") << QColor(90, 60, 40) << fullHeight << 0.0;
    QTest::newRow("крив лист") << QColor(90, 60, 40) << middle << 3.0;
    QTest::newRow("крив лист на светла маса") << QColor(200, 180, 150) << middle << -4.0;
}

void TestSheetFinder::deskIsRemoved()
{
    QFETCH(QColor, desk);
    QFETCH(QRect, sheet);
    QFETCH(double, angle);
    const Sheet found = SheetFinder::find(photoOf(desk, sheet, angle));

    // Най-малкият прав правоъгълник, в който завъртеният лист се побира.
    QTransform turn;
    turn.rotate(angle);
    const QRect expected = turn.mapRect(QRectF(sheet).translated(-sheet.center())).translated(sheet.center()).toRect() & QRect(QPoint(), kPhoto);
    QVERIFY2(isAt(found.box, expected),
             qPrintable(QStringLiteral("Намерен е %1,%2 %3x%4").arg(found.box.x()).arg(found.box.y()).arg(found.box.width()).arg(found.box.height())));
    QCOMPARE(found.image.size(), found.box.size());

    // В празното поле около текста не е останала маса, включително и по ъглите.
    const QRect all = found.image.rect();
    const int margin = angle == 0 ? 50 : 20;
    for (const QRect &edge : {QRect(0, 0, all.width(), margin), QRect(0, all.height() - margin, all.width(), margin),
                              QRect(0, 0, margin, all.height()), QRect(all.width() - margin, 0, margin, all.height())})
        QVERIFY2(darkest(found.image, edge.adjusted(4, 4, -4, -4)) > 215, qPrintable(QString::number(darkest(found.image, edge.adjusted(4, 4, -4, -4)))));
}

// При слаба светлина хартията е сива, а камерата добавя шум: съседните точки се
// различават, без да има нещо ново.
void TestSheetFinder::deskIsRemovedInDarkRoom()
{
    const QRect sheet(640, 80, 640, 910);
    QImage photo = photoOf(QColor(90, 60, 40), sheet).convertToFormat(QImage::Format_Grayscale8);
    QRandomGenerator random(7); // винаги същите "случайни" числа
    for (int y = 0; y < photo.height(); ++y) {
        uchar *row = photo.scanLine(y);
        for (int x = 0; x < photo.width(); ++x)
            row[x] = uchar(std::clamp(row[x] * 2 / 5 + random.bounded(-25, 26), 0, 255));
    }
    const QRect found = SheetFinder::find(photo).box;
    QVERIFY2(isAt(found, sheet), qPrintable(QStringLiteral("Намерен е %1,%2 %3x%4").arg(found.x()).arg(found.y()).arg(found.width()).arg(found.height())));
}

// Разтворена книга: около страниците се вижда тъмната ѝ корица.
void TestSheetFinder::darkCoverIsRemoved()
{
    const QRect pages(360, 110, 1200, 860);
    QImage photo(kPhoto, QImage::Format_RGB32);
    photo.fill(QColor(170, 140, 110));
    QPainter painter(&photo);
    painter.fillRect(pages.adjusted(-16, -16, 16, 16), QColor(30, 30, 60));
    painter.fillRect(pages, kPaper);
    const QList<QRect> lines = drawText(&painter, pages.adjusted(70, 80, -670, -80), kInk) + drawText(&painter, pages.adjusted(670, 80, -70, -80), kInk);
    painter.end();

    const Sheet found = SheetFinder::find(photo);
    QVERIFY(isAt(found.box, pages));
    QVERIFY(keeps(found, photo, lines));
}

void TestSheetFinder::pageWithoutDeskStaysWhole_data()
{
    QTest::addColumn<double>("light"); // колко светлина стига до най-тъмния ъгъл
    QTest::newRow("равна светлина") << 1.0;
    QTest::newRow("единият ъгъл е по-тъмен") << 0.6;
}

void TestSheetFinder::pageWithoutDeskStaysWhole()
{
    QFETCH(double, light);
    QImage photo = photoOf(kPaper, QRect(QPoint(), kPhoto)).convertToFormat(QImage::Format_Grayscale8);
    for (int y = 0; y < photo.height(); ++y) {
        uchar *row = photo.scanLine(y);
        for (int x = 0; x < photo.width(); ++x)
            row[x] = uchar(row[x] * (light + (1 - light) * (double(x) / photo.width() + double(y) / photo.height()) / 2));
    }
    const Sheet found = SheetFinder::find(photo);
    QCOMPARE(found.box, photo.rect());
    QCOMPARE(found.image, photo);
}

void TestSheetFinder::unclearDeskStaysWhole_data()
{
    QTest::addColumn<QBrush>("desk");
    QTest::newRow("бяла маса") << QBrush(QColor(235, 235, 235));
    QImage squares(80, 80, QImage::Format_RGB32);
    squares.fill(QColor(60, 60, 60));
    QPainter painter(&squares);
    painter.fillRect(0, 0, 40, 40, QColor(205, 205, 205));
    painter.fillRect(40, 40, 40, 40, QColor(205, 205, 205));
    painter.end();
    QTest::newRow("покривка на квадрати") << QBrush(squares);
}

// Не е сигурно кое е маса - тогава по-добре да не се маха нищо.
void TestSheetFinder::unclearDeskStaysWhole()
{
    QFETCH(QBrush, desk);
    QImage photo = photoOf(kPaper, QRect(640, 80, 640, 910));
    QPainter painter(&photo);
    painter.setClipRegion(QRegion(photo.rect()) - QRect(640, 80, 640, 910));
    painter.fillRect(photo.rect(), desk);
    painter.end();
    QCOMPARE(SheetFinder::find(photo).box, photo.rect());
}

void TestSheetFinder::lettersOnDarkStripStay_data()
{
    QTest::addColumn<QRect>("sheet");
    QTest::addColumn<QRect>("strip");
    QTest::addColumn<QRect>("title");
    QTest::newRow("отстрани, без маса") << QRect(QPoint(), kPhoto) << QRect(0, 0, 200, 1080) << QRect(30, 300, 140, 60);
    QTest::newRow("най-горе, върху маса") << QRect(640, 80, 640, 910) << QRect(640, 80, 640, 70) << QRect(710, 105, 500, 25);
}

// Лента с бели букви до края на страницата прилича на маса, но е текст.
void TestSheetFinder::lettersOnDarkStripStay()
{
    QFETCH(QRect, sheet);
    QFETCH(QRect, strip);
    QFETCH(QRect, title);
    QImage photo = photoOf(QColor(90, 60, 40), sheet);
    QPainter painter(&photo);
    painter.fillRect(strip, QColor(60, 80, 120));
    QList<QRect> lines = drawText(&painter, title, Qt::white);
    painter.end();
    for (QRect &line : lines)
        line.adjust(-6, -6, 6, 6); // остава и малко място около буквите
    QVERIFY(keeps(SheetFinder::find(photo), photo, lines));
}

void TestSheetFinder::lettersInShadowStay_data()
{
    QTest::addColumn<double>("light"); // каква част от светлината остава в сянката
    QTest::addColumn<bool>("sharp");
    QTest::newRow("рязка сянка") << 0.3 << true;
    QTest::newRow("гръбчето на книгата") << 0.4 << false;
}

// Левият край е в сянка и там има текст, а маса няма.
void TestSheetFinder::lettersInShadowStay()
{
    QFETCH(double, light);
    QFETCH(bool, sharp);
    QImage photo(kPhoto, QImage::Format_RGB32);
    photo.fill(kPaper);
    QPainter painter(&photo);
    const QList<QRect> lines = drawText(&painter, QRect(75, 80, 1700, 900), kInk);
    painter.end();
    for (int x = 0; x < 300; ++x) {
        // Сянката свършва на 150-ата точка: изведнъж или плавно.
        const double dark = sharp ? (x < 150 ? 1.0 : 0.0) : 1 / (1 + std::exp((x - 90) / 8.0));
        const double left = 1 - (1 - light) * dark;
        for (int y = 0; y < photo.height(); ++y) {
            const QColor color = photo.pixelColor(x, y);
            photo.setPixelColor(x, y, QColor(int(color.red() * left), int(color.green() * left), int(color.blue() * left)));
        }
    }
    QVERIFY(keeps(SheetFinder::find(photo), photo, lines));
}

void TestSheetFinder::photoWithoutPageStaysWhole()
{
    QVERIFY(SheetFinder::find(QImage()).image.isNull());
    QImage tiny(40, 60, QImage::Format_RGB32);
    tiny.fill(Qt::black);
    QCOMPARE(SheetFinder::find(tiny).box, tiny.rect());
    QImage strip(12000, 100, QImage::Format_RGB32); // лента, добавена от файл
    strip.fill(Qt::black);
    QCOMPARE(SheetFinder::find(strip).box, strip.rect());
    strip = QImage(100, 12000, QImage::Format_RGB32);
    strip.fill(Qt::black);
    QCOMPARE(SheetFinder::find(strip).box, strip.rect());
    QImage black(kPhoto, QImage::Format_RGB32); // закрит обектив
    black.fill(Qt::black);
    QCOMPARE(SheetFinder::find(black).box, black.rect());
    const QImage card = photoOf(QColor(90, 60, 40), QRect(790, 410, 340, 260)); // визитка, а не страница
    QCOMPARE(SheetFinder::find(card).box, card.rect());
}

QTEST_MAIN(TestSheetFinder)
#include "tst_sheetfinder.moc"
