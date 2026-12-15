// Тестове за OCR: анализ на изхода на Tesseract, познаване на данните от
// корица и (ако Tesseract е инсталиран) истинско разпознаване на
// изображение, нарисувано от самия тест.

#include "ocr.h"

#include <QFont>
#include <QImage>
#include <QPainter>
#include <QTemporaryDir>
#include <QtTest>

class TestOcr : public QObject
{
    Q_OBJECT

private slots:
    void parseTsvGroupsWordsIntoLines();
    void parseTsvSkipsUncertainWords();
    void guessTitleAuthorIsbnYear();
    void guessIgnoresInvalidIsbn();
    void guessEmpty();
    void realRecognition();
    void realSearchablePdf();

private:
    static QString tsvWord(int block, int line, int top, int height, const QString &text, int conf = 95);
    QString drawCover(const QString &path);
    QTemporaryDir m_dir;
};

QString TestOcr::tsvWord(int block, int line, int top, int height, const QString &text, int conf)
{
    // level page block par line word left top width height conf text
    return QStringLiteral("5\t1\t%1\t1\t%2\t1\t10\t%3\t100\t%4\t%5\t%6\n")
        .arg(block).arg(line).arg(top).arg(height).arg(conf).arg(text);
}

void TestOcr::parseTsvGroupsWordsIntoLines()
{
    const QString tsv = QStringLiteral("level\tpage_num\tblock_num\tpar_num\tline_num\tword_num\tleft\ttop\twidth\theight\tconf\ttext\n")
                        + tsvWord(2, 1, 300, 20, "Иван") + tsvWord(2, 1, 302, 22, "Вазов")
                        + tsvWord(1, 1, 50, 60, "ПОД") + tsvWord(1, 1, 52, 58, "ИГОТО")
                        + QStringLiteral("4\t1\t1\t1\t1\t0\t10\t50\t300\t60\t-1\t\n"); // ред (level 4) - пропуска се
    const QList<OcrLine> lines = Ocr::parseTsv(tsv);
    QCOMPARE(lines.size(), 2);
    QCOMPARE(lines[0].text, QStringLiteral("ПОД ИГОТО")); // подредени отгоре надолу
    QCOMPARE(lines[0].height, 60);
    QCOMPARE(lines[1].text, QStringLiteral("Иван Вазов"));
    QCOMPARE(lines[1].top, 300);
}

void TestOcr::parseTsvSkipsUncertainWords()
{
    const QList<OcrLine> lines = Ocr::parseTsv(tsvWord(1, 1, 10, 20, "Заглавие") + tsvWord(1, 1, 10, 20, "~#", 12));
    QCOMPARE(lines.size(), 1);
    QCOMPARE(lines[0].text, QStringLiteral("Заглавие"));
}

void TestOcr::guessTitleAuthorIsbnYear()
{
    const QList<OcrLine> lines = {
        {QStringLiteral("БЪЛГАРСКА КЛАСИКА"), 18, 10},
        {QStringLiteral("Иван Вазов"), 30, 60},
        {QStringLiteral("ПОД"), 70, 150},
        {QStringLiteral("ИГОТО"), 68, 230},
        {QStringLiteral("роман"), 20, 320},
        {QStringLiteral("София, 2019"), 16, 900},
        {QStringLiteral("ISBN 978-0-306-40615-7"), 14, 950},
    };
    const CoverGuess g = Ocr::guessFromCover(lines);
    QCOMPARE(g.title, QStringLiteral("ПОД ИГОТО"));
    QCOMPARE(g.author, QStringLiteral("Иван Вазов"));
    QCOMPARE(g.isbn, QStringLiteral("9780306406157"));
    QCOMPARE(g.year, 2019);
    QVERIFY(g.fullText.contains(QStringLiteral("роман")));
}

void TestOcr::guessIgnoresInvalidIsbn()
{
    const CoverGuess g = Ocr::guessFromCover({{QStringLiteral("Заглавие"), 40, 0},
                                              {QStringLiteral("ISBN 978-0-306-40615-8"), 10, 50}, // грешна контролна цифра
                                              {QStringLiteral("тел. 0888 123 456"), 10, 60}});
    QVERIFY(g.isbn.isEmpty());
    QCOMPARE(g.title, QStringLiteral("Заглавие"));
    QVERIFY(g.author.isEmpty()); // няма ред, който да прилича на име
}

void TestOcr::guessEmpty()
{
    const CoverGuess g = Ocr::guessFromCover({});
    QVERIFY(g.title.isEmpty() && g.author.isEmpty() && g.isbn.isEmpty());
    QCOMPARE(g.year, 0);
}

QString TestOcr::drawCover(const QString &path)
{
    QImage image(1200, 1600, QImage::Format_RGB32);
    image.fill(Qt::white);
    QPainter p(&image);
    p.setPen(Qt::black);
    QFont font(QStringLiteral("Arial"));
    font.setPixelSize(48);
    p.setFont(font);
    p.drawText(QRect(0, 150, 1200, 80), Qt::AlignCenter, QStringLiteral("Иван Вазов"));
    // Заглавие с главни и малки букви. (Само с ГЛАВНИ букви на кирилица
    // Tesseract често ги бърка с латиница - вж. docs/ocr.md.)
    font.setPixelSize(80);
    p.setFont(font);
    p.drawText(QRect(0, 400, 1200, 160), Qt::AlignCenter, QStringLiteral("Под игото"));
    font.setPixelSize(36);
    p.setFont(font);
    p.drawText(QRect(0, 1400, 1200, 60), Qt::AlignCenter, QStringLiteral("ISBN 978-0-306-40615-7"));
    p.end();
    image.save(path);
    return path;
}

void TestOcr::realRecognition()
{
    if (Ocr::findTesseract().isEmpty())
        QSKIP("Tesseract не е инсталиран на този компютър");
    QString error;
    const auto lines = Ocr::recognizeLines(drawCover(m_dir.filePath("cover.png")), &error);
    QVERIFY2(lines, qPrintable(error));
    const CoverGuess g = Ocr::guessFromCover(*lines);
    QCOMPARE(g.title, QStringLiteral("Под игото"));
    QCOMPARE(g.author, QStringLiteral("Иван Вазов"));
    QCOMPARE(g.isbn, QStringLiteral("9780306406157"));
}

void TestOcr::realSearchablePdf()
{
    if (Ocr::findTesseract().isEmpty())
        QSKIP("Tesseract не е инсталиран на този компютър");
    // Папка и име с кирилица и интервали - Tesseract сам не ги разбира.
    QVERIFY(QDir(m_dir.path()).mkpath(QStringLiteral("снимки")));
    const QString page1 = drawCover(m_dir.filePath(QStringLiteral("снимки/страница 1.png")));
    const QString page2 = drawCover(m_dir.filePath("p2.png"));
    const QString pdf = m_dir.filePath(QStringLiteral("книга с интервали.pdf"));
    QString error;
    QVERIFY2(Ocr::makeSearchablePdf({page1, page2}, pdf, &error), qPrintable(error));
    QFile f(pdf);
    QVERIFY(f.open(QIODevice::ReadOnly));
    const QByteArray data = f.readAll();
    QVERIFY(data.startsWith("%PDF-"));
    QCOMPARE(data.count("/Type /Page") - data.count("/Type /Pages"), 2); // две страници
    QVERIFY(!Ocr::makeSearchablePdf({}, pdf, &error));
}

QTEST_MAIN(TestOcr)
#include "tst_ocr.moc"
