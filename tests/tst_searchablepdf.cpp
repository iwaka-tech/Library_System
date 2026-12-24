// Тестове за записването на PDF: структурата на файла, местата на думите и
// данните за книгата (четат се обратно с кода, който чете чужди PDF файлове).

#include "ebookmetadata.h"
#include "searchablepdf.h"

#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>

class TestSearchablePdf : public QObject
{
    Q_OBJECT

private slots:
    void writesPagesAndTable();
    void wordsAreWhereTheyAreOnThePhoto();
    void ordinaryLinesShareOneSize();
    void titleAndAuthorAreReadBack();
    void nothingIsLeftWithoutPages();

private:
    static OcrWord word(const QString &text, const QRect &box, int line = 0);
    QByteArray book(const QList<QImage> &pages, const QList<OcrWord> &words, const QString &title = {}, const QString &author = {});
    // Текстовите команди на първата страница, разархивирани.
    static QString commands(const QByteArray &pdf);

    QTemporaryDir m_dir;
};

OcrWord TestSearchablePdf::word(const QString &text, const QRect &box, int line)
{
    OcrWord w;
    w.text = text;
    w.box = box;
    w.line = line;
    return w;
}

QByteArray TestSearchablePdf::book(const QList<QImage> &pages, const QList<OcrWord> &words, const QString &title, const QString &author)
{
    const QString path = m_dir.filePath(QStringLiteral("книга.pdf"));
    SearchablePdf pdf(path, "font data");
    for (const QImage &page : pages) {
        if (!pdf.addPage(page, words))
            return {};
    }
    QFile file(path);
    return pdf.finish(title, author) && file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QString TestSearchablePdf::commands(const QByteArray &pdf)
{
    // Съдържанието е първият компресиран поток след снимката (DCTDecode).
    const qsizetype at = pdf.indexOf("/FlateDecode", pdf.indexOf("/DCTDecode"));
    const qsizetype start = pdf.indexOf("stream\n", at) + 7, end = pdf.indexOf("\nendstream", start);
    // qUncompress очаква отпред 4 байта с дължината (достатъчна е приблизителна).
    return QString::fromLatin1(qUncompress(QByteArray("\0\1\0\0", 4) + pdf.mid(start, end - start)));
}

void TestSearchablePdf::writesPagesAndTable()
{
    QImage page(800, 1200, QImage::Format_Grayscale8);
    page.fill(Qt::white);
    const QByteArray pdf = book({page, page, page}, {});
    QVERIFY(pdf.startsWith("%PDF-"));
    QVERIFY(pdf.trimmed().endsWith("%%EOF"));
    QCOMPARE(pdf.count("/Type /Page "), 3);
    QVERIFY(pdf.contains("/Count 3"));

    // Всеки ред от таблицата трябва да сочи точно към началото на обекта си.
    const qsizetype table = pdf.mid(pdf.lastIndexOf("startxref") + 9).trimmed().split('\n').first().toLongLong();
    QVERIFY(pdf.mid(table).startsWith("xref\n"));
    const QList<QByteArray> rows = pdf.mid(table).split('\n');
    const int count = rows[1].split(' ')[1].toInt();
    for (int i = 1; i < count; ++i) {
        const qsizetype offset = rows[2 + i].left(10).toLongLong();
        QVERIFY2(pdf.mid(offset).startsWith(QByteArray::number(i) + " 0 obj"), rows[2 + i].constData());
    }
}

void TestSearchablePdf::wordsAreWhereTheyAreOnThePhoto()
{
    // Снимка 500 x 842 пиксела: 1 пиксел е точно 1 точка от листа.
    QImage page(500, 842, QImage::Format_RGB32);
    page.fill(Qt::white);
    const QString text = commands(book({page}, {word(QStringLiteral("Аб"), QRect(100, 200, 40, 20))}));
    // Долният ляв ъгъл е на 100 точки отляво и 842 - 220 отдолу. Две букви по
    // 10 точки (половината от 20) се разтягат двойно, за да запълнят 40.
    QVERIFY2(text.contains(QStringLiteral("/F1 20.00 Tf 200.00 Tz 1 0 0 1 100.00 622.00 Tm <04100431> Tj")), qPrintable(text));
    QVERIFY(text.contains(QStringLiteral("3 Tr"))); // невидим
}

void TestSearchablePdf::ordinaryLinesShareOneSize()
{
    QImage page(500, 842, QImage::Format_RGB32);
    page.fill(Qt::white);
    const QString text = commands(book({page}, {
        word(QStringLiteral("ЗАГЛАВИЕ"), QRect(10, 10, 200, 40), 0),
        word(QStringLiteral("първи"), QRect(10, 100, 50, 20), 1), word(QStringLiteral("ред"), QRect(70, 100, 30, 20), 1),
        word(QStringLiteral("оса"), QRect(10, 130, 30, 17), 2), // без букви с опашка редът е по-нисък
        word(QStringLiteral("трети"), QRect(10, 160, 50, 20), 3),
    }));
    static const QRegularExpression size(QStringLiteral("/F1 ([\\d.]+) Tf"));
    QStringList sizes;
    for (auto it = size.globalMatch(text); it.hasNext();)
        sizes << it.next().captured(1);
    QCOMPARE(sizes, QStringList({"40.00", "20.00", "20.00", "20.00", "20.00"}));
    QVERIFY(text.contains(QStringLiteral("0438" "0020> Tj"))); // след "първи" има интервал
    QVERIFY(text.contains(QStringLiteral("0434> Tj")));        // а след последната дума в реда - няма
}

void TestSearchablePdf::titleAndAuthorAreReadBack()
{
    QImage page(200, 300, QImage::Format_Grayscale8);
    page.fill(Qt::white);
    QVERIFY(!book({page}, {}, QStringLiteral("Анатомия (том 1)"), QStringLiteral("Иван Вазов")).isEmpty());
    const EBookMetadata data = EBookMetadataReader::read(m_dir.filePath(QStringLiteral("книга.pdf")), QStringLiteral("pdf"));
    QCOMPARE(data.title, QStringLiteral("Анатомия (том 1)"));
    QCOMPARE(data.author, QStringLiteral("Иван Вазов"));
}

void TestSearchablePdf::nothingIsLeftWithoutPages()
{
    const QString path = m_dir.filePath("empty.pdf");
    SearchablePdf pdf(path, "font data");
    QVERIFY(!pdf.addPage(QImage(), {}));
    QVERIFY(!pdf.finish());
    QVERIFY(!QFile::exists(path));
}

QTEST_GUILESS_MAIN(TestSearchablePdf)
#include "tst_searchablepdf.moc"
