#include "ebookmetadata.h"

#include "isbn.h"

#include <QDate>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStringDecoder>
#include <QXmlStreamReader>

#include <private/qzipreader_p.h>

namespace {

// Най-много толкова байта четем от един XML файл в архива. Защита от
// "zip бомба": малък архив, който се разархивира до гигабайти.
constexpr qint64 kMaxXmlSize = 4 * 1024 * 1024;

QByteArray zipFile(QZipReader &zip, const QString &name)
{
    for (const QZipReader::FileInfo &info : zip.fileInfoList())
        if (info.filePath == name)
            return info.size <= kMaxXmlSize ? zip.fileData(name) : QByteArray();
    return {};
}

// Първата 4-цифрена година (1450 .. текущата) в текста: "2019-05-01" -> 2019.
int yearIn(const QString &text)
{
    static const QRegularExpression re(QStringLiteral("(?<!\\d)(1[4-9]\\d\\d|20\\d\\d)(?!\\d)"));
    const QRegularExpressionMatch m = re.match(text);
    const int year = m.hasMatch() ? m.captured(1).toInt() : 0;
    return year >= 1450 && year <= QDate::currentDate().year() ? year : 0;
}

QString isbnIn(const QString &text)
{
    const QString n = Isbn::normalize(text.section(QLatin1Char(':'), -1)); // "urn:isbn:978…"
    return Isbn::isValid(n) ? n : QString();
}

// Маха HTML таговете от описанието (в EPUB често е HTML).
QString plain(const QString &html)
{
    static const QRegularExpression tags(QStringLiteral("<[^>]*>"));
    QString text = html;
    text.replace(tags, QStringLiteral(" "));
    text.replace(QStringLiteral("&amp;"), QStringLiteral("&")).replace(QStringLiteral("&lt;"), QStringLiteral("<"))
        .replace(QStringLiteral("&gt;"), QStringLiteral(">")).replace(QStringLiteral("&quot;"), QStringLiteral("\""))
        .replace(QStringLiteral("&nbsp;"), QStringLiteral(" "));
    return text.simplified();
}

void addAuthor(EBookMetadata &m, const QString &name)
{
    const QString n = name.simplified();
    if (n.isEmpty())
        return;
    m.author = m.author.isEmpty() ? n : m.author + QStringLiteral(", ") + n;
}

// Dublin Core полета (dc:title, dc:creator…) - едни и същи в EPUB, DOCX и ODT.
void readDublinCore(const QByteArray &xml, EBookMetadata &m)
{
    QXmlStreamReader r(xml);
    while (!r.atEnd()) {
        r.readNext();
        if (!r.isStartElement())
            continue;
        const QString name = r.name().toString();
        if (name == QLatin1String("title") && m.title.isEmpty()) {
            m.title = r.readElementText(QXmlStreamReader::IncludeChildElements).simplified();
        } else if (name == QLatin1String("creator") || name == QLatin1String("initial-creator")) {
            if (name == QLatin1String("creator") || m.author.isEmpty())
                addAuthor(m, r.readElementText(QXmlStreamReader::IncludeChildElements));
            else
                r.skipCurrentElement();
        } else if (name == QLatin1String("date") && m.year == 0) {
            m.year = yearIn(r.readElementText(QXmlStreamReader::IncludeChildElements));
        } else if (name == QLatin1String("identifier") && m.isbn.isEmpty()) {
            m.isbn = isbnIn(r.readElementText(QXmlStreamReader::IncludeChildElements));
        } else if (name == QLatin1String("publisher") && m.publisher.isEmpty()) {
            m.publisher = r.readElementText(QXmlStreamReader::IncludeChildElements).simplified();
        } else if (name == QLatin1String("language") && m.language.isEmpty()) {
            m.language = r.readElementText(QXmlStreamReader::IncludeChildElements).simplified();
        } else if (name == QLatin1String("description") && m.description.isEmpty()) {
            m.description = plain(r.readElementText(QXmlStreamReader::IncludeChildElements));
        }
    }
}

void readEpub(const QString &path, EBookMetadata &m)
{
    QZipReader zip(path);
    // META-INF/container.xml казва къде е OPF файлът с данните.
    QXmlStreamReader container(zipFile(zip, QStringLiteral("META-INF/container.xml")));
    QString opfPath;
    while (!container.atEnd() && opfPath.isEmpty()) {
        if (container.readNextStartElement() && container.name() == QLatin1String("rootfile"))
            opfPath = container.attributes().value(QStringLiteral("full-path")).toString();
    }
    if (!opfPath.isEmpty())
        readDublinCore(zipFile(zip, opfPath), m);
}

void readDocx(const QString &path, EBookMetadata &m)
{
    QZipReader zip(path);
    readDublinCore(zipFile(zip, QStringLiteral("docProps/core.xml")), m);
    m.year = 0; // в DOCX датата е кога е създаден файлът, а не годината на изданието
}

void readOdt(const QString &path, EBookMetadata &m)
{
    QZipReader zip(path);
    readDublinCore(zipFile(zip, QStringLiteral("meta.xml")), m);
    m.year = 0;
}

void readFb2(const QString &path, EBookMetadata &m)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return;
    // Описанието е в началото; накрая са картинките (base64) - не ни трябват.
    QXmlStreamReader r(file.read(kMaxXmlSize));
    QString section; // title-info или publish-info
    while (!r.atEnd()) {
        r.readNext();
        if (r.isEndElement() && (r.name() == QLatin1String("title-info") || r.name() == QLatin1String("publish-info")))
            section.clear();
        if (r.isEndElement() && r.name() == QLatin1String("description"))
            break;
        if (!r.isStartElement())
            continue;
        const QString name = r.name().toString();
        if (name == QLatin1String("title-info") || name == QLatin1String("publish-info")) {
            section = name;
        } else if (section == QLatin1String("title-info") && name == QLatin1String("author")) {
            QStringList parts;
            while (r.readNextStartElement()) {
                const QString part = r.name().toString();
                const QString text = r.readElementText().simplified();
                if (part == QLatin1String("first-name") || part == QLatin1String("middle-name")
                    || part == QLatin1String("last-name"))
                    parts << text;
            }
            addAuthor(m, parts.join(QLatin1Char(' ')));
        } else if (section == QLatin1String("title-info") && name == QLatin1String("book-title")) {
            m.title = r.readElementText().simplified();
        } else if (section == QLatin1String("title-info") && name == QLatin1String("lang")) {
            m.language = r.readElementText().simplified();
        } else if (section == QLatin1String("title-info") && name == QLatin1String("annotation")) {
            m.description = plain(r.readElementText(QXmlStreamReader::IncludeChildElements));
        } else if (name == QLatin1String("date") && m.year == 0) {
            m.year = yearIn(r.attributes().value(QStringLiteral("value")).toString() + QLatin1Char(' ') + r.readElementText());
        } else if (section == QLatin1String("publish-info") && name == QLatin1String("publisher")) {
            m.publisher = r.readElementText().simplified();
        } else if (section == QLatin1String("publish-info") && name == QLatin1String("year")) {
            if (const int y = yearIn(r.readElementText()))
                m.year = y; // годината на изданието е по-точна от датата на написване
        } else if (section == QLatin1String("publish-info") && name == QLatin1String("isbn")) {
            m.isbn = isbnIn(r.readElementText());
        }
    }
}

// --- PDF ----------------------------------------------------------------
// Пълен PDF анализ е сложен (компресирани обекти и т.н.). Тук търсим
// само двата най-чести случая: /Title (...) в /Info речника и XMP
// (<dc:title>…</dc:title>), които често не са компресирани.

QString pdfString(const QByteArray &data, int pos)
{
    while (pos < data.size() && (data.at(pos) == ' ' || data.at(pos) == '\r' || data.at(pos) == '\n'))
        ++pos;
    QByteArray bytes;
    if (pos < data.size() && data.at(pos) == '(') {
        // Литерален низ: (текст) със скоби в него и \-escape последователности.
        int depth = 1;
        for (++pos; pos < data.size() && depth > 0; ++pos) {
            char c = data.at(pos);
            if (c == '\\' && pos + 1 < data.size()) {
                c = data.at(++pos);
                if (c >= '0' && c <= '7') { // осмичен код \ddd
                    int value = c - '0';
                    for (int i = 0; i < 2 && pos + 1 < data.size() && data.at(pos + 1) >= '0' && data.at(pos + 1) <= '7'; ++i)
                        value = value * 8 + (data.at(++pos) - '0');
                    bytes += char(value);
                    continue;
                }
                static const QByteArray from = "nrtbf", to = "\n\r\t\b\f";
                const int k = from.indexOf(c);
                bytes += k >= 0 ? to.at(k) : c;
                continue;
            }
            if (c == '(')
                ++depth;
            else if (c == ')' && --depth == 0)
                break;
            bytes += c;
        }
    } else if (pos < data.size() && data.at(pos) == '<') {
        const int end = data.indexOf('>', pos);
        bytes = QByteArray::fromHex(data.mid(pos + 1, end - pos - 1));
    } else {
        return {};
    }
    // Низ, който започва с FE FF, е UTF-16BE; иначе е PDFDocEncoding (~Latin-1).
    if (bytes.startsWith("\xFE\xFF"))
        return QString(QStringDecoder(QStringDecoder::Utf16BE).decode(bytes.mid(2))).simplified();
    if (bytes.startsWith("\xEF\xBB\xBF"))
        return QString::fromUtf8(bytes.mid(3)).simplified();
    return QString::fromLatin1(bytes).simplified();
}

QString xmpValue(const QByteArray &data, const QByteArray &tag)
{
    const int start = data.indexOf("<" + tag);
    if (start < 0)
        return {};
    const int end = data.indexOf("</" + tag + ">", start);
    if (end < 0)
        return {};
    return plain(QString::fromUtf8(data.mid(start, end - start)));
}

void readPdf(const QString &path, EBookMetadata &m)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return;
    // Данните обикновено са в началото или в края на файла.
    QByteArray data = file.read(2 * 1024 * 1024);
    if (file.size() > data.size()) {
        file.seek(qMax(qint64(data.size()), file.size() - 256 * 1024));
        data += file.readAll();
    }
    m.title = xmpValue(data, "dc:title");
    QString creator = xmpValue(data, "dc:creator");
    if (m.title.isEmpty()) {
        const int t = data.indexOf("/Title");
        if (t >= 0)
            m.title = pdfString(data, t + 6);
    }
    if (creator.isEmpty()) {
        const int a = data.indexOf("/Author");
        if (a >= 0)
            creator = pdfString(data, a + 7);
    }
    addAuthor(m, creator);
    // Програми като Word слагат заглавие "Microsoft Word - файл.docx" - то не е заглавие.
    if (m.title.startsWith(QLatin1String("Microsoft Word - ")) || m.title.compare(QLatin1String("untitled"), Qt::CaseInsensitive) == 0)
        m.title.clear();
}

// --- MOBI / AZW3 -----------------------------------------------------------
// PalmDB файл. В първия запис има MOBI заглавие, а след него EXTH блок с
// номерирани полета: 100 автор, 101 издател, 103 описание, 104 ISBN,
// 106 дата, 503 заглавие, 524 език.

quint32 be32(const QByteArray &d, int pos)
{
    if (pos < 0 || pos + 4 > d.size())
        return 0;
    const auto *p = reinterpret_cast<const uchar *>(d.constData() + pos);
    return (quint32(p[0]) << 24) | (quint32(p[1]) << 16) | (quint32(p[2]) << 8) | p[3];
}

void readMobi(const QString &path, EBookMetadata &m)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QByteArray d = file.read(1024 * 1024);
    const int rec0 = int(be32(d, 78)); // отместване на първия запис
    if (rec0 <= 0 || d.mid(rec0 + 16, 4) != "MOBI")
        return;
    const quint32 headerLength = be32(d, rec0 + 20);
    const bool utf8 = be32(d, rec0 + 28) == 65001;
    auto decode = [utf8](const QByteArray &b) {
        return (utf8 ? QString::fromUtf8(b) : QString::fromLatin1(b)).simplified();
    };
    // Пълното заглавие (ако няма EXTH 503).
    const quint32 nameOffset = be32(d, rec0 + 84), nameLength = be32(d, rec0 + 88);
    if (nameLength > 0 && nameLength < 1024)
        m.title = decode(d.mid(rec0 + int(nameOffset), int(nameLength)));

    if (!(be32(d, rec0 + 128) & 0x40))
        return; // няма EXTH
    int pos = rec0 + 16 + int(headerLength);
    if (d.mid(pos, 4) != "EXTH")
        return;
    const quint32 count = be32(d, pos + 8);
    pos += 12;
    for (quint32 i = 0; i < count && i < 1000 && pos + 8 <= d.size(); ++i) {
        const quint32 type = be32(d, pos), length = be32(d, pos + 4);
        if (length < 8 || pos + int(length) > d.size())
            break;
        const QString value = decode(d.mid(pos + 8, int(length) - 8));
        switch (type) {
        case 100: addAuthor(m, value); break;
        case 101: m.publisher = value; break;
        case 103: m.description = plain(value); break;
        case 104: m.isbn = isbnIn(value); break;
        case 106: m.year = yearIn(value); break;
        case 503: m.title = value; break;
        case 524: m.language = value; break;
        default: break;
        }
        pos += int(length);
    }
}

} // namespace

EBookMetadata EBookMetadataReader::fromFileName(const QString &fileName)
{
    EBookMetadata m;
    QString base = QFileInfo(fileName).completeBaseName();
    base.replace(QLatin1Char('_'), QLatin1Char(' '));
    base = base.simplified();
    // "Иван Вазов - Под игото" -> автор и заглавие
    const int dash = base.indexOf(QStringLiteral(" - "));
    if (dash > 0) {
        m.author = base.left(dash).trimmed();
        m.title = base.mid(dash + 3).trimmed();
    } else {
        m.title = base;
    }
    return m;
}

EBookMetadata EBookMetadataReader::read(const QString &filePath, const QString &format)
{
    EBookMetadata m;
    if (format == QLatin1String("epub"))
        readEpub(filePath, m);
    else if (format == QLatin1String("docx"))
        readDocx(filePath, m);
    else if (format == QLatin1String("odt"))
        readOdt(filePath, m);
    else if (format == QLatin1String("fb2"))
        readFb2(filePath, m);
    else if (format == QLatin1String("pdf"))
        readPdf(filePath, m);
    else if (format == QLatin1String("mobi") || format == QLatin1String("azw3"))
        readMobi(filePath, m);

    if (m.title.isEmpty()) {
        const EBookMetadata byName = fromFileName(filePath);
        m.title = byName.title;
        if (m.author.isEmpty())
            m.author = byName.author;
    }
    return m;
}
