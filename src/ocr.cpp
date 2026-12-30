#include "ocr.h"

#include "datafolder.h"
#include "isbn.h"

#include <QCoreApplication>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <algorithm>
#include <climits>
#include <cmath>
#include <limits>
#include <memory>
#include <utility>
#include <vector>

namespace {

void setError(QString *errorMessage, const QString &text)
{
    if (errorMessage)
        *errorMessage = text;
}

// Стартира няколко команди едновременно и ги изчаква.
// Аргументите са списък, а не команден ред - така интервали и кавички в
// пътищата не могат да "разчупят" командата.
bool runAll(const QString &program, const QList<QStringList> &commands, const QString &workDir, int timeoutMs,
            const std::atomic_bool *stop, QString *errorMessage)
{
    // Един процес - една нишка. С повече нишки четенето не става по-бързо
    // (измерено: около 2 секунди на страница и така, и така), а заема ядрата,
    // които трябват на камерата и на другите страници.
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("OMP_THREAD_LIMIT"), QStringLiteral("1"));

    std::vector<std::unique_ptr<QProcess>> processes;
    for (const QStringList &arguments : commands) {
        auto process = std::make_unique<QProcess>();
        process->setWorkingDirectory(workDir);
        process->setProcessEnvironment(environment);
        process->start(program, arguments);
        processes.push_back(std::move(process));
    }
    const auto killAll = [&processes] {
        for (auto &process : processes)
            process->kill();
        for (auto &process : processes)
            process->waitForFinished(3000);
    };
    QElapsedTimer timer;
    timer.start();
    for (auto &process : processes) {
        if (!process->waitForStarted(10000)) {
            setError(errorMessage, QStringLiteral("%1 не може да бъде стартиран:\n%2")
                                       .arg(QFileInfo(program).fileName(), process->errorString()));
            killAll();
            return false;
        }
        while (process->state() != QProcess::NotRunning && !process->waitForFinished(200)) {
            const bool stopped = stop && *stop;
            if (stopped || timer.elapsed() > timeoutMs) {
                setError(errorMessage, stopped ? QStringLiteral("Разпознаването е прекъснато.")
                                               : QStringLiteral("Разпознаването отне твърде дълго и беше прекъснато."));
                killAll();
                return false;
            }
        }
        if (process->exitStatus() != QProcess::NormalExit || process->exitCode() != 0) {
            setError(errorMessage, QStringLiteral("%1 завърши с грешка:\n%2")
                                       .arg(QFileInfo(program).fileName(),
                                            QString::fromLocal8Bit(process->readAllStandardError()).trimmed()));
            killAll();
            return false;
        }
    }
    return true;
}

// Папката на Tesseract или празно + съобщение какво да се направи.
QString requireTesseract(QString *errorMessage)
{
    const QString exe = Ocr::findTesseract();
    if (exe.isEmpty())
        setError(errorMessage, QStringLiteral("Tesseract OCR не е намерен. Инсталирайте го (вж. docs/ocr.md) "
                                              "или посочете пътя в settings.ini."));
    return exe;
}

QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// Четирите съседни точки, от които се смята една точка от увеличената снимка,
// и колко тежи всяка от тях.
struct Near4
{
    int index[4];
    float weight[4];
};

QList<Near4> near4(int from, int to)
{
    QList<Near4> result;
    result.reserve(to);
    for (int i = 0; i < to; ++i) {
        const double at = (i + 0.5) * from / to - 0.5; // мястото ѝ в малката снимка
        const int base = int(std::floor(at));
        const double t = at - base, t2 = t * t, t3 = t2 * t;
        // Кривата на Catmull-Rom. Сборът на теглата винаги е 1, а крайните две
        // са отрицателни - те пазят ръба рязък.
        const double weights[4] = {(-t3 + 2 * t2 - t) / 2, (3 * t3 - 5 * t2 + 2) / 2, (-3 * t3 + 4 * t2 + t) / 2, (t3 - t2) / 2};
        Near4 near;
        for (int k = 0; k < 4; ++k) {
            near.index[k] = std::clamp(base - 1 + k, 0, from - 1);
            near.weight[k] = float(weights[k]);
        }
        result << near;
    }
    return result;
}

// Увеличава сива снимка, без да размива буквите. QImage::scaled смята всяка
// точка от двете най-близки и ръбовете стават меки: дребните букви се сливат и
// грешките са с около 10% повече (измерено, вж. docs/ocr.md).
QImage enlarged(const QImage &gray, const QSize &size)
{
    const QList<Near4> columns = near4(gray.width(), size.width()), rows = near4(gray.height(), size.height());
    // Първо само по ширина, после по височина: 4 + 4 умножения вместо 16.
    std::vector<float> wide(size_t(size.width()) * size_t(gray.height()));
    for (int y = 0; y < gray.height(); ++y) {
        const uchar *from = gray.constScanLine(y);
        float *to = wide.data() + size_t(y) * size_t(size.width());
        for (const Near4 &c : columns)
            *to++ = from[c.index[0]] * c.weight[0] + from[c.index[1]] * c.weight[1] + from[c.index[2]] * c.weight[2]
                    + from[c.index[3]] * c.weight[3];
    }
    QImage result(size, QImage::Format_Grayscale8);
    for (int y = 0; y < size.height(); ++y) {
        const Near4 &r = rows.at(y);
        const float *from[4];
        for (int k = 0; k < 4; ++k)
            from[k] = wide.data() + size_t(r.index[k]) * size_t(size.width());
        uchar *to = result.scanLine(y);
        for (int x = 0; x < size.width(); ++x) {
            const float value = from[0][x] * r.weight[0] + from[1][x] * r.weight[1] + from[2][x] * r.weight[2] + from[3][x] * r.weight[3];
            to[x] = uchar(std::clamp(value + 0.5f, 0.0f, 255.0f));
        }
    }
    return result;
}

// Подготвя страницата за Tesseract и връща в какъв мащаб е записана.
// Tesseract под Windows не разбира пътища с кирилица (напр. потребител
// "Иван" -> C:\Users\Иван\...). Затова работим в отделна временна папка, а
// на Tesseract подаваме само името на файла, а не пълния път.
double writePage(const QImage &page, const QString &path, Ocr::Layout layout, QString *errorMessage)
{
    // Дребните снимки (уеб камера) се увеличават, докато буквите станат високи
    // колкото при скенер - така грешките намаляват (измерено, вж. docs/ocr.md).
    // Гледа се височината: широкият кадър не прави буквите по-едри. Огромните
    // снимки (телефон) се смаляват, за да не се чака.
    const double largest = 3000.0 / std::max({page.width(), page.height(), 1});
    double scale = largest < 1 ? largest
                   : page.height() < 1600 ? std::min({3.0, 2160.0 / std::max(1, page.height()), largest})
                                          : 1.0;
    // Няколко реда един под друг: височината не казва колко са едри буквите.
    // Увеличават се най-много, докато листът стане голям колкото една страница.
    if (layout == Ocr::Layout::Lines) {
        const double byHeight = 6000.0 / std::max(1, page.height());
        scale = std::min({4.0, 3000.0 / std::max(1, page.width()), std::max(1.0, byHeight), 5 * byHeight}); // над 32 767 точки Tesseract отказва
    }
    QImage prepared = page.convertToFormat(QImage::Format_Grayscale8);
    const QSize size(qRound(page.width() * scale), qRound(page.height() * scale));
    if (scale > 1)
        prepared = enlarged(prepared, size);
    else if (scale < 1)
        prepared = prepared.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_Grayscale8);
    // PGM = сивата снимка без компресия: пише се и се чете мигновено.
    if (page.isNull() || !prepared.save(path, "PGM")) {
        setError(errorMessage, QStringLiteral("Снимката не може да бъде подготвена за разпознаване."));
        return 0;
    }
    return scale;
}

// Думите от речника, който Tesseract носи със себе си за всеки език. Вадят се
// веднъж, с двете помощни програми от неговата папка, и се пазят в кеша.
// Няма ли ги (инсталирани са по избор), четенето работи и без речник.
WordList loadWords(const QString &tesseract, const QString &language)
{
    const QDir folder = QFileInfo(tesseract).dir();
    const QFileInfo model(folder.filePath(QStringLiteral("tessdata/%1.traineddata").arg(language)));
    const QDir cache(QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/ocr-words"));
    const QFileInfo saved(cache.filePath(language + QStringLiteral(".txt")));
    if (saved.exists() && saved.lastModified() > model.lastModified())
        return WordList(readFile(saved.filePath()));

    const QString extract = folder.filePath(QStringLiteral("combine_tessdata.exe"));
    const QString toText = folder.filePath(QStringLiteral("dawg2wordlist.exe"));
    QTemporaryDir work;
    if (!model.exists() || !QFileInfo::exists(extract) || !QFileInfo::exists(toText) || !work.isValid())
        return {};
    const QString dawg = language + QStringLiteral(".lstm-word-dawg");
    const QString letters = language + QStringLiteral(".lstm-unicharset");
    const QString text = language + QStringLiteral(".txt");
    if (!runAll(extract, {{QStringLiteral("-e"), model.filePath(), dawg, letters}}, work.path(), 30000, nullptr, nullptr)
        || !runAll(toText, {{letters, dawg, text}}, work.path(), 30000, nullptr, nullptr))
        return {};
    const WordList words(readFile(work.filePath(text)));
    if (!words.isEmpty() && cache.mkpath(QStringLiteral("."))) {
        QSaveFile file(saved.filePath()); // записва се наведнъж - никога не остава половин файл
        if (file.open(QIODevice::WriteOnly) && file.write(words.data()) == words.data().size())
            file.commit();
    }
    return words;
}

struct Dictionaries
{
    WordList bulgarian;
    WordList english;
};

// Зареждат се при първото четене. (Статична променлива във функция се създава
// само веднъж, дори две нишки да я поискат едновременно.)
const Dictionaries &dictionaries(const QString &tesseract)
{
    static const Dictionaries loaded{loadWords(tesseract, QStringLiteral("bul")),
                                     loadWords(tesseract, QStringLiteral("eng"))};
    return loaded;
}

// Големината на шрифта, позната от височината на реда. Самата височина лъже: в
// "на човека" няма нито една висока буква, а в "ГРИЖИ" - нито една с опашка
// надолу. Затова се смята каква част от шрифта заемат точно тези букви.
double fontSize(const OcrLine &line)
{
    static const QRegularExpression tall(QStringLiteral("[\\p{Lu}\\dбфёйѝbdfhijklt]"));
    static const QRegularExpression tail(QStringLiteral("[ДЦЩдцщруфQgjpqy]"));
    const double above = tall.match(line.text).hasMatch() ? 0.72 : 0.52;
    const double below = tail.match(line.text).hasMatch() ? 0.20 : 0;
    return line.height / (above + below);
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
    return findTesseract(QCoreApplication::applicationDirPath());
}

QString Ocr::findTesseract(const QString &programFolder)
{
    const QSettings settings(DataFolder::settingsFile(), QSettings::IniFormat);
    const QStringList places{settings.value(QStringLiteral("ocr/tesseract")).toString(),
                             // В готовата папка Tesseract върви с програмата.
                             QDir(programFolder).filePath(QStringLiteral("tesseract/tesseract.exe")),
                             QStringLiteral("C:/Program Files/Tesseract-OCR/tesseract.exe")};
    for (const QString &place : places) {
        if (!place.isEmpty() && QFileInfo(place).isExecutable())
            return place;
    }
    return QStandardPaths::findExecutable(QStringLiteral("tesseract"));
}

bool Ocr::isKnownWord(const QString &text)
{
    const Dictionaries &known = dictionaries(findTesseract());
    return OcrWords::isKnown(text, known.bulgarian) || OcrWords::isKnown(text, known.english);
}

QList<OcrLine> Ocr::linesOf(const QList<OcrWord> &words)
{
    struct Line
    {
        QStringList words;
        int height = 0;
        int top = INT_MAX;
    };
    QMap<int, Line> lines; // номер на ред -> думите в него
    for (const OcrWord &word : words) {
        if (word.confidence < 30)
            continue;
        Line &line = lines[word.line];
        line.words << word.text;
        line.height = qMax(line.height, word.box.height());
        line.top = qMin(line.top, word.box.top());
    }
    QList<OcrLine> result;
    for (const Line &line : std::as_const(lines))
        result.append({line.words.join(QLatin1Char(' ')), line.height, line.top});
    std::stable_sort(result.begin(), result.end(), [](const OcrLine &a, const OcrLine &b) { return a.top < b.top; });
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
    double largest = 0;
    for (const OcrLine &line : std::as_const(candidates))
        largest = std::max(largest, fontSize(line));
    // Заглавие: съседните редове с шрифт поне 80% от най-големия.
    QStringList title;
    QList<int> titleIndexes;
    for (int i = 0; i < candidates.size(); ++i) {
        if (fontSize(candidates[i]) >= largest * 0.8) {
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
        if (best < 0 || fontSize(candidates[i]) > fontSize(candidates[best]))
            best = i;
    }
    if (best >= 0)
        guess.author = candidates[best].text.simplified();
    return guess;
}

void Ocr::fitToInk(QList<OcrWord> *words, const QImage &page)
{
    // Началото на рамката винаги е точно. Затова думата свършва най-късно там,
    // където започва следващата.
    for (qsizetype i = 0; i + 1 < words->size(); ++i) {
        OcrWord &word = (*words)[i];
        const OcrWord &next = words->at(i + 1);
        if (next.line == word.line && next.box.left() > word.box.left())
            word.box.setRight(std::min(word.box.right(), next.box.left() - 1));
    }

    const QImage gray = page.convertToFormat(QImage::Format_Grayscale8);
    for (OcrWord &word : *words) {
        const QRect box = word.box & gray.rect();
        if (box.width() < 2 || box.height() < 8)
            continue;
        QList<int> points; // яркостта на всички точки в рамката
        QList<int> darkest(box.height(), 255), darkestDown(box.width(), 255); // най-тъмната на всеки ред и колона
        qint64 least = std::numeric_limits<qint64>::max();
        int middle = 0; // редът с най-много мастило - той със сигурност е от думата
        for (int y = 0; y < box.height(); ++y) {
            const uchar *row = gray.constScanLine(box.top() + y);
            qint64 sum = 0;
            for (int x = box.left(); x <= box.right(); ++x) {
                const int point = row[x];
                points << point;
                darkest[y] = std::min(darkest.at(y), point);
                darkestDown[x - box.left()] = std::min(darkestDown.at(x - box.left()), point);
                sum += point;
            }
            if (sum < least) {
                least = sum;
                middle = y;
            }
        }
        const auto share = [&points](double part) { // стойността, под която е тази част от точките
            const auto at = points.begin() + qsizetype(double(points.size() - 1) * part);
            std::nth_element(points.begin(), at, points.end());
            return *at;
        };
        const int ink = share(0.05), paper = share(0.75), limit = paper - (paper - ink) * 3 / 10;
        if (ink == paper)
            continue; // вътре няма нищо
        // Нагоре и надолу, докато има мастило. Малка дупка се прескача (чертата
        // над "й"), а опашките на съседния ред са по-далеч и остават отвън.
        const int gap = box.height() / 8 + 1;
        int top = middle, bottom = middle;
        for (int y = middle - 1; y >= 0 && top - y <= gap; --y) {
            if (darkest.at(y) < limit)
                top = y;
        }
        for (int y = middle + 1; y < box.height() && y - bottom <= gap; ++y) {
            if (darkest.at(y) < limit)
                bottom = y;
        }
        int end = box.width() - 1; // и празното след последната буква
        while (end > 0 && darkestDown.at(end) >= limit)
            --end;
        word.box = QRect(box.left(), box.top() + top, end + 1, bottom - top + 1);
    }
}

std::optional<QList<OcrWord>> Ocr::readWords(const QImage &page, Light light, QString *errorMessage,
                                             const std::atomic_bool *stop, Layout layout)
{
    const QString exe = requireTesseract(errorMessage);
    if (exe.isEmpty())
        return std::nullopt;
    QTemporaryDir work;
    const double scale = writePage(page, work.filePath(QStringLiteral("page.pgm")), layout, errorMessage);
    if (scale == 0)
        return std::nullopt;

    // tesseract page.pgm bul -l bul … tsv  ->  bul.tsv
    QList<QStringList> commands;
    for (const QString &language : {QStringLiteral("bul"), QStringLiteral("eng")}) {
        QStringList arguments{QStringLiteral("page.pgm"), language, QStringLiteral("-l"), language};
        if (light == Light::Uneven)
            arguments << QStringLiteral("-c") << QStringLiteral("thresholding_method=2");
        if (layout == Layout::Lines)
            arguments << QStringLiteral("--psm") << QStringLiteral("6");
        commands << (arguments << QStringLiteral("tsv"));
    }
    if (!runAll(exe, commands, work.path(), 120000, stop, errorMessage))
        return std::nullopt;

    const Dictionaries &known = dictionaries(exe);
    QList<OcrWord> words = OcrWords::choose(OcrWords::parse(QString::fromUtf8(readFile(work.filePath(QStringLiteral("bul.tsv"))))),
                                            OcrWords::parse(QString::fromUtf8(readFile(work.filePath(QStringLiteral("eng.tsv"))))),
                                            known.bulgarian, known.english);
    // Обратно в пикселите на подадената снимка.
    for (OcrWord &word : words)
        word.box = QRect(qRound(word.box.x() / scale), qRound(word.box.y() / scale), qRound(word.box.width() / scale),
                         qRound(word.box.height() / scale));
    fitToInk(&words, page);
    return words;
}

int Ocr::rotationToUpright(const QImage &page, const std::atomic_bool *stop)
{
    const QString exe = requireTesseract(nullptr);
    QTemporaryDir work;
    if (exe.isEmpty() || writePage(page, work.filePath(QStringLiteral("page.pgm")), Layout::Page, nullptr) == 0)
        return 0;
    // --psm 0 = само посоката и азбуката, без четене. Резултатът е в page.osd.
    if (!runAll(exe, {{QStringLiteral("page.pgm"), QStringLiteral("page"), QStringLiteral("--psm"), QStringLiteral("0"),
                       QStringLiteral("-l"), QStringLiteral("osd")}},
                work.path(), 60000, stop, nullptr))
        return 0;
    const QString text = QString::fromUtf8(readFile(work.filePath(QStringLiteral("page.osd"))));
    static const QRegularExpression rotate(QStringLiteral("Rotate:\\s*(\\d+)"));
    static const QRegularExpression confidence(QStringLiteral("Orientation confidence:\\s*([\\d.]+)"));
    // Под 2 е по-скоро налучкване: верните отговори в пробите бяха над 7.
    if (confidence.match(text).captured(1).toDouble() < 2)
        return 0;
    return rotate.match(text).captured(1).toInt() % 360;
}

QByteArray Ocr::invisibleFont(QString *errorMessage)
{
    const QString exe = requireTesseract(errorMessage);
    if (exe.isEmpty())
        return {};
    const QString path = QFileInfo(exe).dir().filePath(QStringLiteral("tessdata/pdf.ttf"));
    const QByteArray font = readFile(path);
    if (font.isEmpty())
        setError(errorMessage, QStringLiteral("Липсва файлът %1. Инсталирайте Tesseract отново.").arg(QDir::toNativeSeparators(path)));
    return font;
}
