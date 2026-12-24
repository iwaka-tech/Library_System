#include "searchablepdf.h"

#include <QBuffer>
#include <QDateTime>

#include <algorithm>

namespace {

// Първите обекти са винаги едни и същи.
enum FixedObject { kCatalog = 1, kPages, kFont, kCidFont, kGlyphMap, kToUnicode, kFontInfo, kFontFile };

// Дългата страна на листа: 842 точки = 297 мм (A4).
constexpr double kPageLongEdge = 842;
// Снимката в PDF файла. Стига за четене и при увеличение, а книга от 200
// страници остава разумно голяма.
constexpr int kImageLongEdge = 2000;
constexpr int kJpegQuality = 75;

QByteArray number(double value)
{
    return QByteArray::number(value, 'f', 2);
}

// Без компресия файлът пак е валиден, но излишно голям. Qt слага пред
// компресираните данни 4 байта с дължината - в PDF те не трябва да ги има.
QByteArray deflated(const QByteArray &data)
{
    return qCompress(data, 9).mid(4);
}

// Текст като шестнайсетичен низ: "Аб" -> "04100431" (UTF-16, по 2 байта на знак).
QByteArray hexUtf16(const QString &text)
{
    QByteArray hex;
    for (QChar c : text)
        hex += QByteArray::number(c.unicode(), 16).rightJustified(4, '0');
    return hex;
}

// Заглавието и авторът: FEFF отпред казва, че текстът е в UTF-16.
QByteArray infoString(const QString &text)
{
    return "<FEFF" + hexUtf16(text) + ">";
}

// Редът на страницата: поредни думи с един номер, които са на една височина.
using Line = QList<OcrWord>;

QList<Line> linesOf(const QList<OcrWord> &words)
{
    QList<Line> lines;
    for (const OcrWord &word : words) {
        if (word.text.trimmed().isEmpty() || word.box.isEmpty())
            continue;
        const bool sameLine = !lines.isEmpty() && lines.last().last().line == word.line
                              && word.box.top() < lines.last().last().box.bottom()
                              && word.box.bottom() > lines.last().last().box.top();
        if (!sameLine)
            lines << Line();
        lines.last() << word;
    }
    return lines;
}

// Височината на буквите в реда. Не най-голямата, а почти най-голямата:
// веднъж на много думи се случва кутия, обхванала и съседния ред.
int heightOf(const Line &line)
{
    QList<int> heights;
    for (const OcrWord &word : line)
        heights << word.box.height();
    std::sort(heights.begin(), heights.end());
    return heights.at((heights.size() - 1) * 4 / 5);
}

int median(QList<int> values)
{
    if (values.isEmpty())
        return 0;
    std::nth_element(values.begin(), values.begin() + values.size() / 2, values.end());
    return values.at(values.size() / 2);
}

// Командите, които "изписват" невидимия текст. scale: пиксел -> точка от листа.
QByteArray textCommands(const QList<OcrWord> &words, double scale, double pageHeight)
{
    const QList<Line> lines = linesOf(words);
    QList<int> heights;
    for (const Line &line : lines)
        heights << heightOf(line);
    const int usual = median(heights);

    QByteArray out = "BT\n3 Tr\n"; // 3 = невидим текст
    for (qsizetype l = 0; l < lines.size(); ++l) {
        const Line &line = lines[l];
        // Обикновените редове получават съвсем еднакъв шрифт - по разликата в
        // размера студентското приложение познава кое е заглавие.
        const int height = qAbs(heights[l] - usual) * 5 <= usual ? usual : heights[l];
        const double fontSize = height * scale;
        for (qsizetype i = 0; i < line.size(); ++i) {
            const OcrWord &word = line[i];
            // Долният край е този на съседните думи: "оса" няма опашка надолу
            // като "ура", но двете стоят на един ред. Само на съседните, а не
            // на целия ред, защото снимката може да е леко наклонена.
            int bottom = word.box.bottom();
            for (qsizetype k = std::max<qsizetype>(0, i - 3); k <= std::min(line.size() - 1, i + 3); ++k) {
                if (line[k].box.height() * 2 <= height * 3)
                    bottom = std::max(bottom, line[k].box.bottom());
            }
            // Всички букви в шрифта са широки половин височина. Думата се
            // разтяга или свива, докато стане колкото на снимката.
            const double natural = double(word.text.size()) * 0.5 * fontSize;
            const double stretch = 100 * word.box.width() * scale / natural;
            const bool last = i + 1 == line.size();
            out += "/F1 " + number(fontSize) + " Tf " + number(stretch) + " Tz 1 0 0 1 " + number(word.box.left() * scale) + ' '
                   + number(pageHeight - (bottom + 1) * scale) + " Tm <" + hexUtf16(last ? word.text : word.text + QLatin1Char(' ')) + "> Tj\n";
        }
    }
    return out + "ET\n";
}

} // namespace

SearchablePdf::SearchablePdf(const QString &path, const QByteArray &font)
    : m_file(path)
{
    m_ok = m_file.open(QIODevice::WriteOnly);
    if (!m_ok)
        return;
    // Вторият ред е с байтове над 127 - така програмите познават, че файлът
    // не е чист текст, и не го променят при копиране.
    write("%PDF-1.5\n%\xE2\xE3\xCF\xD3\n");
    m_offsets.resize(kFontFile);
    writeObject(kCatalog, "<< /Type /Catalog /Pages 2 0 R >>");

    // Шрифтът е по идея на Tesseract ("GlyphLessFont"): код на знак = номерът
    // му в Unicode, а всички знаци сочат към една и съща празна буква.
    writeObject(kFont, "<< /Type /Font /Subtype /Type0 /BaseFont /GlyphLessFont /Encoding /Identity-H "
                       "/DescendantFonts [4 0 R] /ToUnicode 6 0 R >>");
    writeObject(kCidFont, "<< /Type /Font /Subtype /CIDFontType2 /BaseFont /GlyphLessFont /DW 500 /CIDToGIDMap 5 0 R "
                          "/CIDSystemInfo << /Registry (Adobe) /Ordering (Identity) /Supplement 0 >> /FontDescriptor 7 0 R >>");
    QByteArray glyphs;
    for (int i = 0; i < 65536; ++i)
        glyphs += QByteArrayView("\0\1", 2); // знак i -> буква 1
    writeStream(kGlyphMap, "/Filter /FlateDecode", deflated(glyphs));
    // ToUnicode: как от кода на знака се стига до буквата при търсене и копиране.
    writeStream(kToUnicode, "/Filter /FlateDecode", deflated(
        "/CIDInit /ProcSet findresource begin\n12 dict begin\nbegincmap\n"
        "/CIDSystemInfo << /Registry (Adobe) /Ordering (UCS) /Supplement 0 >> def\n"
        "/CMapName /Adobe-Identity-UCS def\n/CMapType 2 def\n"
        "1 begincodespacerange\n<0000> <FFFF>\nendcodespacerange\n"
        "1 beginbfrange\n<0000> <FFFF> <0000>\nendbfrange\n"
        "endcmap\nCMapName currentdict /CMap defineresource pop\nend\nend\n"));
    writeObject(kFontInfo, "<< /Type /FontDescriptor /FontName /GlyphLessFont /Flags 5 /FontBBox [0 0 500 1000] /ItalicAngle 0 "
                           "/Ascent 1000 /Descent -1 /CapHeight 1000 /StemV 80 /FontFile2 8 0 R >>");
    writeStream(kFontFile, "/Filter /FlateDecode /Length1 " + QByteArray::number(font.size()), deflated(font));
}

int SearchablePdf::newObject()
{
    m_offsets << 0;
    return int(m_offsets.size());
}

void SearchablePdf::write(const QByteArray &data)
{
    m_ok = m_ok && m_file.write(data) == data.size();
}

void SearchablePdf::writeObject(int number, const QByteArray &body)
{
    m_offsets[number - 1] = m_file.pos();
    write(QByteArray::number(number) + " 0 obj\n" + body + "\nendobj\n");
}

void SearchablePdf::writeStream(int number, const QByteArray &dictionary, const QByteArray &data)
{
    writeObject(number, "<< " + dictionary + " /Length " + QByteArray::number(data.size()) + " >>\nstream\n" + data + "\nendstream");
}

bool SearchablePdf::addPage(const QImage &page, const QList<OcrWord> &words)
{
    if (!m_ok || page.isNull())
        return false;
    const int longEdge = std::max(page.width(), page.height());
    const double toPoints = kPageLongEdge / longEdge;
    const double width = page.width() * toPoints, height = page.height() * toPoints;

    QImage image = longEdge > kImageLongEdge
                       ? page.scaled(kImageLongEdge, kImageLongEdge, Qt::KeepAspectRatio, Qt::SmoothTransformation)
                       : page;
    const bool gray = image.isGrayscale();
    image = image.convertToFormat(gray ? QImage::Format_Grayscale8 : QImage::Format_RGB888);
    QByteArray jpeg; // PDF приема JPEG направо, без преобразуване
    QBuffer buffer(&jpeg);
    buffer.open(QIODevice::WriteOnly);
    if (!image.save(&buffer, "JPG", kJpegQuality))
        return false;

    const int pageObject = newObject(), content = newObject(), picture = newObject();
    writeStream(picture, "/Type /XObject /Subtype /Image /Filter /DCTDecode /BitsPerComponent 8 /Width " + QByteArray::number(image.width())
                             + " /Height " + QByteArray::number(image.height()) + " /ColorSpace " + (gray ? "/DeviceGray" : "/DeviceRGB"), jpeg);
    // Снимката запълва листа, а текстът е отгоре. Нулата е в долния ляв ъгъл.
    writeStream(content, "/Filter /FlateDecode",
                deflated("q " + number(width) + " 0 0 " + number(height) + " 0 0 cm /Im1 Do Q\n" + textCommands(words, toPoints, height)));
    writeObject(pageObject, "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 " + number(width) + ' ' + number(height) + "] /Contents "
                                + QByteArray::number(content) + " 0 R /Resources << /Font << /F1 3 0 R >> /XObject << /Im1 "
                                + QByteArray::number(picture) + " 0 R >> >> >>");
    m_pages << pageObject;
    return m_ok;
}

bool SearchablePdf::finish(const QString &title, const QString &author)
{
    if (!m_ok || m_pages.isEmpty())
        return false;
    QByteArray kids;
    for (int page : std::as_const(m_pages))
        kids += QByteArray::number(page) + " 0 R ";
    writeObject(kPages, "<< /Type /Pages /Count " + QByteArray::number(m_pages.size()) + " /Kids [" + kids + "] >>");

    QByteArray info = "<< /Producer (LibrarySystem) /CreationDate (D:"
                      + QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMddHHmmss")).toLatin1() + "Z)";
    if (!title.isEmpty())
        info += " /Title " + infoString(title);
    if (!author.isEmpty())
        info += " /Author " + infoString(author);
    const int infoObject = newObject();
    writeObject(infoObject, info + " >>");

    // Таблицата: по 20 байта на ред, за да може програмата да отиде направо на
    // нужния обект. Първият ред е задължителен и не сочи към нищо.
    const qint64 table = m_file.pos();
    const QByteArray count = QByteArray::number(m_offsets.size() + 1);
    QByteArray rows = "xref\n0 " + count + "\n0000000000 65535 f \n";
    for (qint64 offset : std::as_const(m_offsets))
        rows += QByteArray::number(offset).rightJustified(10, '0') + " 00000 n \n";
    write(rows + "trailer\n<< /Size " + count + " /Root 1 0 R /Info " + QByteArray::number(infoObject) + " 0 R >>\nstartxref\n"
          + QByteArray::number(table) + "\n%%EOF\n");
    return m_ok && m_file.commit();
}
