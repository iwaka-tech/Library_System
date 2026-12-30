#include "pagecheck.h"

#include "hiddentext.h"
#include "inkmap.h"
#include "pagelines.h"
#include "sheetfinder.h"
#include "skippedtext.h"

#include <QMap>
#include <QTransform>

#include <algorithm>
#include <iterator>
#include <numeric>
#include <optional>

namespace {

// Под толкова думи страницата на практика не е прочетена.
constexpr int kFewWords = 5;
// Под тази средна увереност прочетеното е предимно грешно. При снимките,
// с които е мерено, четливите страници са над 74, а обърнатите - под 50.
constexpr double kPoorConfidence = 65;
// Под толкова точки ширина на буквата грешките растат бързо (измерено, вж.
// docs/ocr.md). Когато страница от учебник изпълва кадъра на камера с 1080
// точки, буквите са широки 9-11 точки, а от скенер - над 20.
constexpr double kSmallLetter = 9.5;

// Колко широка е една буква, по средата между най-тесните и най-широките думи.
// Празно = думите са твърде малко, за да се съди (корица, лист само с номер).
//
// Мери се ширината, защото височината понякога лъже: при шумна снимка Tesseract
// дава за дума рамка, висока колкото целия ред.
std::optional<double> letterWidth(const QList<OcrWord> &words)
{
    QList<double> widths;
    for (const OcrWord &w : words) {
        if (w.text.size() >= 4)
            widths << double(w.box.width()) / double(w.text.size());
    }
    if (widths.size() < 20)
        return std::nullopt;
    std::nth_element(widths.begin(), widths.begin() + widths.size() / 2, widths.end());
    return widths.at(widths.size() / 2);
}

// Колко "добър" е прочитът: общият брой букви в думите, в които Tesseract е сигурен.
qsizetype goodLetters(const QList<OcrWord> &words)
{
    return std::accumulate(words.begin(), words.end(), qsizetype(0), [](qsizetype sum, const OcrWord &w) {
        return sum + (w.confidence >= 60 ? w.text.size() : 0);
    });
}

bool isPoor(const QList<OcrWord> &words)
{
    return words.size() < kFewWords || PageCheck::averageConfidence(words) < kPoorConfidence;
}

// Мястото, което първото четене е подминало, наистина ли е прочетено после?
// (Там може да има и петно, стрелка или щрих от чертеж.)
bool isClear(const OcrWord &word)
{
    return !word.skipped || (word.confidence >= 60 && !word.doubtful);
}

// "3 реда", "1 ред"
QString lines(int count)
{
    return count == 1 ? QStringLiteral("1 ред") : QStringLiteral("%1 реда").arg(count);
}

} // namespace

bool PageCheck::isSideways(const QList<OcrWord> &words)
{
    int longWords = 0, standing = 0;
    for (const OcrWord &w : words) {
        if (w.text.size() < 4)
            continue;
        ++longWords;
        if (w.box.height() > w.box.width())
            ++standing;
    }
    return longWords >= 3 && standing * 2 > longWords;
}

double PageCheck::averageConfidence(const QList<OcrWord> &words)
{
    if (words.isEmpty())
        return 0;
    double sum = 0;
    for (const OcrWord &w : words)
        sum += w.confidence;
    return sum / double(words.size());
}

InkLook PageCheck::inkLook(const QImage &page, const QList<OcrWord> &words)
{
    InkLook look;
    if (page.isNull())
        return look;
    // За тази проверка стига малко копие на снимката.
    const int longEdge = std::max(page.width(), page.height());
    const double scale = std::min(1.0, 1100.0 / longEdge);
    const QImage gray = page.scaled(std::max(1, qRound(page.width() * scale)), std::max(1, qRound(page.height() * scale)),
                                    Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                            .convertToFormat(QImage::Format_Grayscale8);
    const int width = gray.width(), height = gray.height();

    // Листът се дели на квадратчета с височината на един ред. (Ако няма
    // прочетени думи - колкото е обичайният ред: около 70 на страница.)
    const int cell = std::max(6, qRound(OcrWords::usualHeight(words, longEdge / 70) * scale));
    const int columns = width / cell, rows = height / cell;
    if (columns == 0 || rows == 0)
        return look;
    // Покритите от прочетена дума, с половин ред запас наоколо.
    QList<bool> covered(qsizetype(columns) * rows, false);
    const double margin = cell / 2.0;
    for (const OcrWord &word : words) {
        const int fromX = std::max(0, int((word.box.left() * scale - margin) / cell));
        const int toX = std::min(columns - 1, int((word.box.right() * scale + margin) / cell));
        const int fromY = std::max(0, int((word.box.top() * scale - margin) / cell));
        const int toY = std::min(rows - 1, int((word.box.bottom() * scale + margin) / cell));
        for (int y = fromY; y <= toY; ++y)
            for (int x = fromX; x <= toX; ++x)
                covered[qsizetype(y) * columns + x] = true;
    }

    const InkMap ink(gray, 2 * cell);
    QList<int> dark(covered.size(), 0); // тъмни точки във всяко квадратче
    // За "прилича ли на текст": листът се дели на отвесни ивици по 6 квадратчета
    // (1-2 думи) и за всяка се броят непрочетените тъмни точки ред по ред.
    constexpr int kStrip = 6;
    const int strips = std::max(1, columns / kStrip);
    QList<int> profile(qsizetype(strips) * height, 0);
    for (int y = 0; y < rows * cell; ++y) {
        for (int x = 0; x < columns * cell; ++x) {
            if (!ink.at(x, y))
                continue;
            const qsizetype index = qsizetype(y / cell) * columns + x / cell;
            ++dark[index];
            const int strip = x / (cell * kStrip);
            if (!covered[index] && strip < strips)
                ++profile[qsizetype(strip) * height + y];
        }
    }

    int unread = 0;
    for (qsizetype i = 0; i < dark.size(); ++i) {
        // Букви запълват между 6% и 60% от мястото си: по-малкото е прашинка,
        // а по-голямото - плътно петно или сянка.
        const double share = double(dark[i]) / (cell * cell);
        if (share <= 0.06 || share >= 0.6)
            continue;
        ++look.cells;
        if (!covered[i])
            ++unread;
    }
    look.unread = look.cells > 0 ? double(unread) / look.cells : 0;

    // Текстът е на редове: тъмна ивица с височината на буквите, празно, пак
    // тъмна… Картинката е тъмна или светла както дойде. Броим каква част от
    // тъмното е в поредици от поне 3 такива редуващи се ивици.
    int allBands = 0, textBands = 0;
    for (int strip = 0; strip < strips; ++strip) {
        QList<int> chain; // височините на поредните "редове"
        const auto closeChain = [&chain, &textBands] {
            if (chain.size() >= 3)
                textBands += std::accumulate(chain.begin(), chain.end(), 0);
            chain.clear();
        };
        const int *counts = profile.constData() + qsizetype(strip) * height;
        int lastEnd = -1;
        for (int y = 0; y < height;) {
            if (counts[y] * 100 < cell * kStrip * 8) { // под 8% от ширината на ивицата - празно
                ++y;
                continue;
            }
            const int start = y;
            while (y < height && counts[y] * 100 >= cell * kStrip * 3)
                ++y;
            const int size = y - start, gap = start - lastEnd;
            // Дългата тъмна ивица (ръбът на масата, гънката на книгата, остра
            // сянка) е ЕДНО нещо, което не е текст - не бива да натежи над
            // десетките редове до нея.
            allBands += std::min(size, 2 * cell);
            if (lastEnd >= 0 && (gap * 100 < cell * 15 || gap * 10 > cell * 25))
                closeChain(); // твърде близо или твърде далеч от предишния ред
            if (size * 10 >= cell * 3 && size * 10 <= cell * 18)
                chain << size;
            else
                closeChain();
            lastEnd = y;
        }
        closeChain();
    }
    look.textLike = allBands > 0 ? double(textBands) / allBands : 0;
    return look;
}

QStringList PageCheck::problemsOf(const QList<OcrWord> &words, const QSize &pageSize, const InkLook &ink, const QList<QRect> &pageLines)
{
    if (words.size() < kFewWords) {
        if (ink.missedText())
            return {QStringLiteral("Текстът не се чете. Размазана ли е снимката?")};
        // Нито една ясна дума. Така изглежда и празният лист, и съвсем
        // размазаният, в който буквите са се слели с хартията. Програмата не
        // може да ги различи със сигурност - затова пита, вместо да премълчи.
        // Номер на страница или надпис под картинка стига: щом той се чете,
        // снимката е ясна.
        const bool clear = std::any_of(words.begin(), words.end(), [](const OcrWord &w) {
            return w.confidence >= 70 && OcrWords::letterCount(w.text) > 0;
        });
        return clear ? QStringList()
                     : QStringList{QStringLiteral("На нея не се вижда текст. Ако не е празна или само с картинка, снимайте я пак.")};
    }
    if (averageConfidence(words) < kPoorConfidence)
        return {QStringLiteral("Текстът се чете трудно – снимката е размазана, тъмна, от твърде далеч или обърната.")};

    QStringList problems;
    const int letter = OcrWords::usualHeight(words, 30);

    if (ink.missedText())
        problems << QStringLiteral("Част от текста не може да се прочете – размазана е или е в сянка.");

    // Отрязан край: много редове опират точно в ръба на снимката.
    QMap<int, QList<OcrWord>> byLine;
    for (const OcrWord &w : words)
        byLine[w.line] << w;
    const int nearEdge = std::max(2, letter * 35 / 100);
    int longLines = 0, cutLeft = 0, cutRight = 0, withGap = 0;
    for (QList<OcrWord> &line : byLine) {
        if (line.size() < 3)
            continue;
        ++longLines;
        std::sort(line.begin(), line.end(), [](const OcrWord &a, const OcrWord &b) { return a.box.left() < b.box.left(); });
        if (line.first().box.left() <= nearEdge)
            ++cutLeft;
        if (line.last().box.right() >= pageSize.width() - nearEdge)
            ++cutRight;
        for (qsizetype i = 1; i < line.size(); ++i) {
            const QRect gap(line[i - 1].box.topRight(), line[i].box.bottomLeft());
            const bool empty = std::none_of(pageLines.begin(), pageLines.end(), [&gap](const QRect &l) { return gap.intersects(l); });
            if (gap.width() > 12 * letter && empty) {
                ++withGap;
                break;
            }
        }
    }
    const auto many = [longLines](int count) { return count >= 3 && count * 4 >= longLines; };
    if (many(cutLeft) || many(cutRight)) {
        const QString side = many(cutLeft) && many(cutRight) ? QStringLiteral("от двете страни")
                             : many(cutLeft)                 ? QStringLiteral("отляво")
                                                             : QStringLiteral("отдясно");
        problems << QStringLiteral("Текстът е отрязан %1 (%2 опират в ръба на снимката).").arg(side, lines(std::max(cutLeft, cutRight)));
    }
    // Отблясък: няколко реда имат голяма дупка по средата. Така изглежда и
    // таблицата без рамка.
    if (withGap >= 3)
        problems << QStringLiteral("В %1 има голямо празно място по средата. Ако не е таблица, вероятно е отблясък.").arg(lines(withGap));

    const auto doubtful = std::count_if(words.begin(), words.end(), [](const OcrWord &w) { return w.doubtful; });
    if (doubtful >= 10 && doubtful * 100 >= words.size() * 15)
        problems << QStringLiteral("%1 от %2 думи са съмнителни. Снимайте я от по-близо или с по-добра камера.")
                        .arg(doubtful).arg(words.size());
    return problems;
}

bool PageCheck::isTooFar(const QList<OcrWord> &words, const QSize &photo, const QRect &sheet)
{
    const std::optional<double> letter = letterWidth(words);
    if (!letter || *letter >= kSmallLetter)
        return false;
    // Каква част от кадъра е заета? Около текста има и бели полета - затова,
    // ако се съди по него, границата е по-ниска.
    QRect used = sheet;
    int limit = 90;
    if (sheet.size() == photo) {
        used = QRect();
        for (const OcrWord &w : words)
            used |= w.box;
        limit = 70;
    }
    return used.width() * 100 < photo.width() * limit && used.height() * 100 < photo.height() * limit;
}

PageReading PageCheck::read(const QImage &page, const std::atomic_bool *stop)
{
    PageReading result;
    result.page = page;
    const auto stopped = [stop] { return stop && *stop; };

    // Чете се само листът: масата около него обърква Tesseract, рамките на
    // таблиците - също. Накрая местата на думите се преместват обратно - от
    // листа към цялата снимка.
    QList<QRect> pageLines;
    const auto findSheet = [&pageLines](const QImage &photo) {
        Sheet sheet = SheetFinder::find(photo);
        sheet.image = PageLines::erased(sheet.image, &pageLines);
        return sheet;
    };
    Sheet sheet = findSheet(page);
    auto words = Ocr::readWords(sheet.image, Ocr::Light::Even, &result.error, stop);
    if (!words)
        return result;
    InkLook ink = inkLook(sheet.image, *words);

    // Има редове, които не са прочетени. Най-честата причина е сянка: една
    // граница тъмно/светло за целия лист "удавя" част от текста.
    if (ink.missedText() && !stopped()) {
        const auto again = Ocr::readWords(sheet.image, Ocr::Light::Uneven, nullptr, stop);
        if (again && goodLetters(*again) > goodLetters(*words)) {
            words = again;
            ink = inkLook(sheet.image, *words);
        }
    }

    // Почти нищо не се чете или думите "стоят" изправени: снимана е наопаки или настрани.
    const bool sideways = isSideways(*words);
    if ((sideways || isPoor(*words)) && ink.cells > 0 && !stopped()) {
        int degrees = Ocr::rotationToUpright(sheet.image, stop);
        if (degrees == 0 && sideways)
            degrees = 270; // само така завъртян текст Tesseract успява да прочете и без да се изправи
        if (degrees != 0 && !stopped()) {
            const QImage turned = page.transformed(QTransform().rotate(degrees));
            const Sheet turnedSheet = findSheet(turned);
            const auto upright = Ocr::readWords(turnedSheet.image, Ocr::Light::Even, nullptr, stop);
            if (upright && !isSideways(*upright) && (sideways ? !isPoor(*upright) : goodLetters(*upright) > goodLetters(*words))) {
                words = upright;
                sheet = turnedSheet;
                ink = inkLook(sheet.image, *words);
                result.page = turned;
                result.rotated = degrees;
            }
        }
    }

    // Останало ли е нещо непрочетено? Лошата снимка и без това ще се прави пак.
    if (!stopped() && (words->size() < kFewWords || !isPoor(*words))) {
        SkippedText::complete(&*words, sheet.image, [stop](const QImage &list) {
            return Ocr::readWords(list, Ocr::Light::Even, nullptr, stop, Ocr::Layout::Lines).value_or(QList<OcrWord>());
        });
        HiddenText::mark(&*words, sheet.image);
    }

    // За качеството на снимката се съди само по ясно прочетеното.
    QList<OcrWord> clear;
    std::copy_if(words->cbegin(), words->cend(), std::back_inserter(clear), isClear);
    ink = inkLook(sheet.image, clear);
    for (QList<OcrWord> *list : {&*words, &clear}) {
        for (OcrWord &word : *list)
            word.box.translate(sheet.box.topLeft());
    }
    for (QRect &line : pageLines)
        line.translate(sheet.box.topLeft());
    result.words = *words;
    result.problems = problemsOf(clear, result.page.size(), ink, pageLines);
    result.tooFar = isTooFar(clear, result.page.size(), sheet.box);
    return result;
}
