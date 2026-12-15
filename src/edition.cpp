#include "edition.h"

#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QSet>

#include <private/qzipreader_p.h>

namespace {

struct FormatInfo
{
    const char *code;
    const char *name;
};

// Редът тук е редът в менютата.
const FormatInfo kFormats[] = {
    {"epub", "EPUB"},
    {"pdf", "PDF"},
    {"docx", "Word (DOCX)"},
    {"doc", "Word 97-2003 (DOC)"},
    {"odt", "OpenDocument (ODT)"},
    {"txt", "Текст (TXT)"},
    {"fb2", "FictionBook (FB2)"},
    {"mobi", "Kindle (MOBI)"},
    {"azw3", "Kindle (AZW3)"},
    {"cbz", "Комикс (CBZ)"},
    {"cbr", "Комикс (CBR)"},
};

void setError(QString *errorMessage, const QString &text)
{
    if (errorMessage)
        *errorMessage = text;
}

// Има ли в ZIP архива файл с това име (за EPUB, DOCX, ODT, CBZ).
bool zipHas(QZipReader &zip, const QString &name)
{
    for (const QZipReader::FileInfo &info : zip.fileInfoList())
        if (info.filePath == name)
            return true;
    return false;
}

} // namespace

QStringList EditionFormat::allCodes()
{
    QStringList codes;
    for (const FormatInfo &f : kFormats)
        codes << QString::fromLatin1(f.code);
    return codes;
}

QString EditionFormat::displayName(const QString &code)
{
    for (const FormatInfo &f : kFormats)
        if (code == QLatin1String(f.code))
            return QString::fromUtf8(f.name);
    return code;
}

QString EditionFormat::fromFileName(const QString &fileName)
{
    const QString suffix = QFileInfo(fileName).suffix().toLower();
    return allCodes().contains(suffix) ? suffix : QString();
}

QString EditionFormat::fileDialogFilter()
{
    QStringList patterns;
    for (const QString &code : allCodes())
        patterns << QStringLiteral("*.") + code;
    return QStringLiteral("Електронни издания (%1)").arg(patterns.join(QLatin1Char(' ')));
}

QString EditionFormat::humanSize(qint64 bytes)
{
    return QLocale(QLocale::Bulgarian).formattedDataSize(bytes, 1, QLocale::DataSizeSIFormat);
}

bool EditionFormat::contentMatches(const QString &code, const QString &filePath, QString *errorMessage)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        setError(errorMessage, QStringLiteral("Файлът не може да бъде отворен:\n%1").arg(file.errorString()));
        return false;
    }
    if (file.size() == 0) {
        setError(errorMessage, QStringLiteral("Файлът е празен."));
        return false;
    }
    if (file.size() > MaxFileSize) {
        setError(errorMessage, QStringLiteral("Файлът е %1 - най-много %2.")
                                   .arg(humanSize(file.size()), humanSize(MaxFileSize)));
        return false;
    }
    const QByteArray head = file.read(64 * 1024);
    file.close();

    bool ok = false;
    if (code == QLatin1String("pdf")) {
        // Някои програми слагат няколко байта преди "%PDF" - позволено до 1 KB.
        const int pos = head.indexOf("%PDF-");
        ok = pos >= 0 && pos < 1024;
    } else if (code == QLatin1String("doc")) {
        ok = head.startsWith(QByteArray::fromHex("D0CF11E0A1B11AE1")); // OLE2 (стар Office)
    } else if (code == QLatin1String("mobi") || code == QLatin1String("azw3")) {
        ok = head.mid(60, 8) == "BOOKMOBI"; // PalmDB заглавие
    } else if (code == QLatin1String("cbr")) {
        ok = head.startsWith("Rar!\x1A\x07");
    } else if (code == QLatin1String("fb2")) {
        ok = head.contains("<FictionBook");
    } else if (code == QLatin1String("txt")) {
        // Текст: без нулеви байтове (те има само в двоични файлове).
        // UTF-16 текстът има нулеви байтове, но започва с BOM.
        ok = !head.contains('\0') || head.startsWith("\xFF\xFE") || head.startsWith("\xFE\xFF");
    } else {
        // epub, docx, odt, cbz са ZIP архиви - проверяваме и какво има вътре.
        if (!head.startsWith("PK\x03\x04")) {
            ok = false;
        } else {
            QZipReader zip(filePath);
            if (zip.status() != QZipReader::NoError) {
                ok = false;
            } else if (code == QLatin1String("epub")) {
                ok = zipHas(zip, QStringLiteral("META-INF/container.xml"));
            } else if (code == QLatin1String("docx")) {
                ok = zipHas(zip, QStringLiteral("word/document.xml"));
            } else if (code == QLatin1String("odt")) {
                ok = zipHas(zip, QStringLiteral("content.xml"));
            } else {
                ok = !zip.fileInfoList().isEmpty(); // cbz: архив с изображения
            }
        }
    }
    if (!ok)
        setError(errorMessage, QStringLiteral("Файлът е с разширение .%1, но съдържанието му не е %2.\n"
                                              "Възможно е да е повреден или преименуван.")
                                   .arg(code, displayName(code)));
    return ok;
}
