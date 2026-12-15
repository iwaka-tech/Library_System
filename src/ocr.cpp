#include "ocr.h"

#include "isbn.h"

#include <QDate>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <algorithm>

namespace {

void setError(QString *errorMessage, const QString &text)
{
    if (errorMessage)
        *errorMessage = text;
}

// Стартира tesseract с аргументите (списък, а не команден ред - така
// интервали и кавички в пътищата не могат да "разчупят" командата).
// Tesseract под Windows не разбира пътища с кирилица (напр. потребител
// "Иван" -> C:\Users\Иван\...). Затова работим в отделна временна папка
// с латински имена на файловете и подаваме само имената, а не пълните пътища.
bool runTesseract(const QStringList &arguments, const QString &workDir, int timeoutMs, QByteArray *output,
                  QString *errorMessage)
{
    const QString exe = Ocr::findTesseract();
    if (exe.isEmpty()) {
        setError(errorMessage, QStringLiteral("Tesseract OCR не е намерен. Инсталирайте го (вж. docs/ocr.md) "
                                              "или посочете пътя в settings.ini."));
        return false;
    }
    QProcess process;
    process.setWorkingDirectory(workDir);
    process.start(exe, arguments);
    if (!process.waitForStarted(10000)) {
        setError(errorMessage, QStringLiteral("Tesseract не може да бъде стартиран:\n%1").arg(process.errorString()));
        return false;
    }
    if (!process.waitForFinished(timeoutMs)) {
        process.kill();
        process.waitForFinished(3000);
        setError(errorMessage, QStringLiteral("Разпознаването отне твърде дълго и беше прекъснато."));
        return false;
    }
    if (output)
        *output = process.readAllStandardOutput();
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        setError(errorMessage, QStringLiteral("Tesseract завърши с грешка:\n%1")
                                   .arg(QString::fromLocal8Bit(process.readAllStandardError()).trimmed()));
        return false;
    }
    return true;
}

// Прилича ли редът на име на автор: 2-4 думи, всяка с главна буква, без цифри.
bool looksLikeName(const QString &text)
{
    static const QRegularExpression word(QStringLiteral("^\\p{Lu}[\\p{L}.'-]*$"));
    const QStringList words = text.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (words.size() < 2 || words.size() > 4)
        return false;
    for (const QString &w : words)
        if (!word.match(w).hasMatch())
            return false;
    return true;
}

} // namespace

QString Ocr::findTesseract()
{
    const QString ini = QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
                            .filePath(QStringLiteral("settings.ini"));
    const QString configured = QSettings(ini, QSettings::IniFormat).value(QStringLiteral("ocr/tesseract")).toString();
    if (!configured.isEmpty() && QFileInfo(configured).isExecutable())
        return configured;
    const QString standard = QStringLiteral("C:/Program Files/Tesseract-OCR/tesseract.exe");
    if (QFileInfo(standard).isExecutable())
        return standard;
    return QStandardPaths::findExecutable(QStringLiteral("tesseract"));
}

QList<OcrLine> Ocr::parseTsv(const QString &tsv)
{
    // Колони: level page_num block_num par_num line_num word_num left top width height conf text
    // level 5 = дума. Думите с еднакви block/par/line са на един ред.
    struct Acc
    {
        QStringList words;
        int height = 0;
        int top = INT_MAX;
    };
    QMap<QString, Acc> lines; // ключът пази реда на появяване (блок/абзац/ред, допълнени с нули)
    const QStringList rows = tsv.split(QLatin1Char('\n'));
    for (const QString &row : rows) {
        const QStringList c = row.split(QLatin1Char('\t'));
        if (c.size() < 12 || c[0] != QLatin1String("5"))
            continue;
        const QString text = c[11].trimmed();
        if (text.isEmpty() || c[10].toDouble() < 30) // много несигурни думи пропускаме
            continue;
        const QString key = QStringLiteral("%1/%2/%3/%4")
                                .arg(c[1].toInt(), 4, 10, QLatin1Char('0')).arg(c[2].toInt(), 4, 10, QLatin1Char('0'))
                                .arg(c[3].toInt(), 4, 10, QLatin1Char('0')).arg(c[4].toInt(), 4, 10, QLatin1Char('0'));
        Acc &acc = lines[key];
        acc.words << text;
        acc.height = qMax(acc.height, c[9].toInt());
        acc.top = qMin(acc.top, c[7].toInt());
    }
    QList<OcrLine> result;
    for (const Acc &acc : lines)
        result.append({acc.words.join(QLatin1Char(' ')), acc.height, acc.top});
    std::sort(result.begin(), result.end(), [](const OcrLine &a, const OcrLine &b) { return a.top < b.top; });
    return result;
}

CoverGuess Ocr::guessFromCover(const QList<OcrLine> &lines)
{
    CoverGuess guess;
    QStringList texts;
    for (const OcrLine &l : lines)
        texts << l.text;
    guess.fullText = texts.join(QLatin1Char('\n'));

    // ISBN: поредица от цифри, тирета и интервали (и X накрая), проверена с контролната цифра.
    static const QRegularExpression isbnRe(QStringLiteral("(?:ISBN[^0-9]{0,5})?([0-9][0-9 -]{8,16}[0-9Xx])"));
    auto it = isbnRe.globalMatch(guess.fullText);
    while (it.hasNext() && guess.isbn.isEmpty()) {
        const QString candidate = Isbn::normalize(it.next().captured(1));
        if (Isbn::isValid(candidate))
            guess.isbn = candidate;
    }
    static const QRegularExpression yearRe(QStringLiteral("(?<!\\d)(1[5-9]\\d\\d|20\\d\\d)(?!\\d)"));
    auto years = yearRe.globalMatch(guess.fullText);
    while (years.hasNext() && guess.year == 0) {
        const int y = years.next().captured(1).toInt();
        if (y <= QDate::currentDate().year())
            guess.year = y;
    }

    // Само "истинските" редове - без ISBN реда и без съвсем къси (шум).
    QList<OcrLine> candidates;
    for (const OcrLine &l : lines) {
        const QString t = l.text.simplified();
        if (t.size() < 2 || t.contains(QStringLiteral("ISBN"), Qt::CaseInsensitive)
            || (!guess.isbn.isEmpty() && Isbn::normalize(t).contains(guess.isbn)))
            continue;
        candidates << l;
    }
    if (candidates.isEmpty())
        return guess;
    const int maxHeight = std::max_element(candidates.begin(), candidates.end(),
                                           [](const OcrLine &a, const OcrLine &b) { return a.height < b.height; })->height;
    // Заглавие: съседните редове с шрифт поне 80% от най-големия.
    QStringList title;
    QList<int> titleIndexes;
    for (int i = 0; i < candidates.size(); ++i) {
        if (candidates[i].height * 10 >= maxHeight * 8) {
            if (!titleIndexes.isEmpty() && titleIndexes.last() != i - 1)
                break; // само една поредица от редове
            title << candidates[i].text.simplified();
            titleIndexes << i;
        }
    }
    guess.title = title.join(QLatin1Char(' '));
    // Автор: от останалите редове - най-едрият, който прилича на име.
    int best = -1;
    for (int i = 0; i < candidates.size(); ++i) {
        if (titleIndexes.contains(i) || !looksLikeName(candidates[i].text.simplified()))
            continue;
        if (best < 0 || candidates[i].height > candidates[best].height)
            best = i;
    }
    if (best >= 0)
        guess.author = candidates[best].text.simplified();
    return guess;
}

std::optional<QList<OcrLine>> Ocr::recognizeLines(const QString &imagePath, QString *errorMessage)
{
    QTemporaryDir work;
    if (!QFile::copy(imagePath, work.filePath(QStringLiteral("image.png")))) {
        setError(errorMessage, QStringLiteral("Снимката не може да бъде прочетена: %1").arg(imagePath));
        return std::nullopt;
    }
    QByteArray output;
    // "stdout" = резултатът да се отпечата, а не да се запише във файл.
    if (!runTesseract({QStringLiteral("image.png"), QStringLiteral("stdout"), QStringLiteral("-l"), Languages,
                       QStringLiteral("tsv")},
                      work.path(), 120000, &output, errorMessage))
        return std::nullopt;
    return parseTsv(QString::fromUtf8(output));
}

bool Ocr::makeSearchablePdf(const QStringList &imagePaths, const QString &outputPdf, QString *errorMessage)
{
    if (imagePaths.isEmpty()) {
        setError(errorMessage, QStringLiteral("Няма снимки на страници."));
        return false;
    }
    // Tesseract приема текстов файл със списък от изображения (по едно на ред)
    // и прави от тях един PDF с по една страница за всяко. Снимките се
    // копират като p0001.png, p0002.png… (вж. runTesseract за кирилицата).
    QTemporaryDir work;
    QByteArray list;
    for (int i = 0; i < imagePaths.size(); ++i) {
        const QString name = QStringLiteral("p%1.%2").arg(i + 1, 4, 10, QLatin1Char('0'))
                                 .arg(QFileInfo(imagePaths[i]).suffix().toLower());
        if (!QFile::copy(imagePaths[i], work.filePath(name))) {
            setError(errorMessage, QStringLiteral("Снимката не може да бъде прочетена: %1").arg(imagePaths[i]));
            return false;
        }
        list += name.toLatin1() + '\n';
    }
    QFile listFile(work.filePath(QStringLiteral("pages.txt")));
    if (!listFile.open(QIODevice::WriteOnly) || listFile.write(list) != list.size()) {
        setError(errorMessage, listFile.errorString());
        return false;
    }
    listFile.close();
    // По минута на страница - достатъчно и за бавен компютър.
    // Tesseract добавя ".pdf" към името "book" сам.
    if (!runTesseract({QStringLiteral("pages.txt"), QStringLiteral("book"), QStringLiteral("-l"), Languages,
                       QStringLiteral("pdf")},
                      work.path(), 60000 * int(imagePaths.size()) + 30000, nullptr, errorMessage))
        return false;
    const QString result = work.filePath(QStringLiteral("book.pdf"));
    if (!QFileInfo::exists(result)) {
        setError(errorMessage, QStringLiteral("Tesseract не създаде PDF файл."));
        return false;
    }
    QFile::remove(outputPdf);
    if (!QFile::copy(result, outputPdf)) {
        setError(errorMessage, QStringLiteral("PDF файлът не може да бъде записан в %1.").arg(outputPdf));
        return false;
    }
    return true;
}
