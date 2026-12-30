#include "sheetfinder.h"

#include <QList>

#include <algorithm>
#include <cmath>

namespace {

// Търси се в намалено копие: по-бързо е, а и шумът на камерата се изглажда.
// Буквите трябва още да се виждат - затова не е съвсем малко.
constexpr int kMapEdge = 960;

// Разликите в яркостта са от 0 до 255.
constexpr int kLeastContrast = 20; // с поне толкова хартията е по-светла от масата

// Размерите са в точки от намаленото копие.
constexpr int kMargin = 8;      // поне толкова празно поле има между ръба на листа и текста
constexpr int kThin = 24;       // тъмно, по-тясно от това, е буква или черта; по-широкото е сянка
constexpr int kKeepAround = 12; // толкова място се пази около нещо непознато

enum class Side { Left, Right, Top, Bottom };

// Какво има по пътя от края на снимката навътре.
enum class Found {
    Nothing,    // само маса до другия край
    PaperAtRim, // хартията започва от самия край - там няма маса
    Paper,      // масата свършва и започва хартия
    DarkEdge,   // същото, но между тях има тъмна черта: корица или тясна сянка
    Something   // буква, молив, шарка… не знаем какво е
};

struct Stop
{
    Found found = Found::Nothing;
    int step = 0; // колко точки от края са маса
};

// Стойността, под която са share (0-1) от числата. 0.5 = медианата.
int percentile(QList<int> values, double share)
{
    if (values.isEmpty())
        return 0;
    const qsizetype index = std::min(values.size() - 1, qsizetype(double(values.size()) * share));
    std::nth_element(values.begin(), values.begin() + index, values.end());
    return values.at(index);
}

// Колко светла е хартията. Страницата е в средата на кадъра, а буквите заемат
// под една четвърт от нея - значи три четвърти от точките не са по-светли.
int paperLevel(const QImage &map)
{
    QList<int> middle;
    for (int y = map.height() * 3 / 10; y < map.height() * 7 / 10; y += 2)
        for (int x = map.width() * 3 / 10; x < map.width() * 7 / 10; x += 2)
            middle << map.constScanLine(y)[x];
    return percentile(middle, 0.75);
}

// Снимката като редици от точки, които тръгват от избрания край навътре. Така
// едно и също търсене работи и за четирите страни.
QList<QList<int>> pathsFrom(const QImage &map, Side side)
{
    const bool alongRows = side == Side::Left || side == Side::Right;
    const int lines = alongRows ? map.height() : map.width(), steps = alongRows ? map.width() : map.height();
    QList<QList<int>> paths(lines, QList<int>(steps));
    for (int y = 0; y < map.height(); ++y) {
        const uchar *row = map.constScanLine(y);
        for (int x = 0; x < map.width(); ++x) {
            const int line = alongRows ? y : x;
            const int step = side == Side::Left    ? x
                             : side == Side::Right ? map.width() - 1 - x
                             : side == Side::Top   ? y
                                                   : map.height() - 1 - y;
            paths[line][step] = row[x];
        }
    }
    return paths;
}

// Колко рязко трябва да се промени яркостта, за да е нещо ново, а не шарка.
struct Limits
{
    int jump = 0;      // от масата към хартията
    int leastDrop = 0; // към буква: поне с толкова потъмнява
    int bright = 0;    // над това краят на снимката може вече да е хартия
};

Stop follow(const QList<int> &path, const Limits &limits)
{
    const int steps = int(path.size());
    const auto averageOf3 = [&path](int from) { return (path.at(from) + path.at(from + 1) + path.at(from + 2)) / 3; };
    // Ръбът е размазан на няколко точки. Ако спрем на първата, до листа остава тъмна черта.
    const auto afterBlur = [&path, steps](int i, int level) {
        const int end = std::min(steps - 1, i + 6);
        while (i < end && (path.at(i) < level || path.at(i + 1) > path.at(i) + 2))
            ++i;
        return i;
    };
    // Светло ли е и нататък? Полето на страницата е широко, а белите букви върху
    // тъмна лента са тесни.
    const auto isPaperFrom = [&path, steps](int from, int level) {
        for (int i = from; i < from + kMargin; ++i) {
            if (i >= steps || path.at(i) < level)
                return false;
        }
        return true;
    };

    const int start = averageOf3(0);
    const Stop paperAtRim{Found::PaperAtRim, 0};
    const Stop unknown = start > limits.bright ? paperAtRim : Stop{Found::Something, 0};
    for (int i = 3; i + 3 <= steps; ++i) {
        const int before = averageOf3(i - 3);
        // Тънката черта личи в една точка, а размазаният ръб - чак в три.
        const int lightest = std::max(path.at(i), averageOf3(i)), darkest = std::min(path.at(i), averageOf3(i));
        // В сянка и хартията, и буквите са тъмни. Затова потъмняването се мери
        // с каква част е паднала яркостта, а не само с колко.
        const int drop = std::clamp(before * 2 / 5, limits.leastDrop, limits.jump);
        const int light = before + limits.jump / 2;
        Stop stop;
        if (lightest - before >= limits.jump) {
            stop = {Found::Paper, afterBlur(i, light)};
        } else if (before - darkest >= drop) {
            int back = i; // къде пак става както преди
            while (back < i + 2 && path.at(back) > before - drop / 2)
                ++back; // средното от 3 точки гледа напред: тъмното може да започва след 1-2
            while (back < steps && back <= i + kThin && path.at(back) <= before - drop / 2)
                ++back;
            if (back == steps || back > i + kThin)
                continue; // широко тъмно: сянката на книгата, която също пада върху масата
            stop = {Found::DarkEdge, afterBlur(back, light)};
        } else {
            continue;
        }
        if (!isPaperFrom(stop.step, light))
            return unknown;
        if (averageOf3(stop.step) - start >= limits.jump)
            return stop;
        // Пак е толкова светло, колкото в края на снимката: или и там е хартия,
        // а между тях има картинка или пръст, или това пак е масата, след предмет.
        if (start > limits.bright)
            return paperAtRim;
        i = stop.step + 2;
    }
    return start > limits.bright ? paperAtRim : Stop{Found::Nothing, steps};
}

// Колко точки от всяка редица са маса, гледано от една страна:
//   0                   - не се знае;
//   дължината на редица - по цялата редица няма друго освен маса.
// Празно = от тази страна няма маса или не е сигурно, че е маса.
QList<int> deskFrom(const QImage &map, Side side, int paper)
{
    const QList<QList<int>> paths = pathsFrom(map, side);
    const int lines = int(paths.size());
    // Самият край на снимката: колко е светъл и с колко се различават съседните
    // точки (от шума на камерата и шарките на масата).
    QList<int> rim, differences;
    for (const QList<int> &path : paths) {
        for (int i = 0; i < 10; ++i) {
            rim << path.at(i);
            differences << std::abs(path.at(i + 1) - path.at(i));
        }
    }
    const int contrast = paper - percentile(rim, 0.25); // стига и на една четвърт от края да има маса
    const int noise = 6 * percentile(differences, 0.5);
    const Limits limits{std::max({kLeastContrast, contrast / 4, noise}), std::max(15, noise), paper - contrast / 2};

    QList<Stop> stops;
    for (const QList<int> &path : paths)
        stops << follow(path, limits);

    // Лист върху маса: почти навсякъде тъмното свършва с хартия. Ако редиците
    // спират другаде, това са шарки, предмети или самият текст.
    const auto count = [&stops](Found found) {
        return int(std::count_if(stops.begin(), stops.end(), [found](const Stop &stop) { return stop.found == found; }));
    };
    const int edges = count(Found::Paper) + count(Found::DarkEdge), unknown = count(Found::Something);
    if (edges * 5 < lines || edges * 2 < unknown * 3)
        return {};

    QList<int> desk; // -1 = непознато
    for (const Stop &stop : std::as_const(stops))
        desk << (stop.found == Found::Something ? -1 : stop.step);
    // Прашинка спира само една-две редици. Средната по големина от 5 съседни я
    // пропуска, а редът с букви е по-висок и остава.
    QList<int> result(lines);
    for (int i = 0; i < lines; ++i)
        result[i] = percentile(desk.mid(std::clamp(i - 2, 0, lines - 5), 5), 0.5);
    // Непознатото остава, заедно с малко място около него.
    const QList<int> smooth = result;
    for (int i = 0; i < lines; ++i) {
        for (int k = std::max(0, i - kKeepAround); smooth.at(i) < 0 && k < std::min(lines, i + kKeepAround + 1); ++k)
            result[k] = 0;
    }
    return result;
}

// Къде е листът по един ред или по една колона, според двата срещуположни края.
struct Range
{
    int from = 0, to = 0;  // между намерените ръбове
    bool closed = false;   // намерени са и двата ръба
    bool onlyDesk = false; // поне от единия край не се вижда друго освен маса
};

QList<Range> rangesBetween(const QList<int> &deskBefore, const QList<int> &deskAfter, int lines, int length)
{
    QList<Range> ranges;
    for (int i = 0; i < lines; ++i) {
        const int before = deskBefore.isEmpty() ? 0 : deskBefore.at(i), after = deskAfter.isEmpty() ? 0 : deskAfter.at(i);
        Range range{before == length ? 0 : before, length - 1 - (after == length ? 0 : after)};
        if (range.from > range.to)
            range = Range{0, length - 1}; // двата края си противоречат - не се знае
        range.closed = range.from > 0 && range.to < length - 1;
        range.onlyDesk = before == length || after == length;
        ranges << range;
    }
    return ranges;
}

// Коя точка от намаленото копие е от листа.
QList<bool> sheetPoints(const QImage &map, int paper)
{
    const int width = map.width(), height = map.height();
    const QList<Range> rows = rangesBetween(deskFrom(map, Side::Left, paper), deskFrom(map, Side::Right, paper), height, width);
    const QList<Range> columns = rangesBetween(deskFrom(map, Side::Top, paper), deskFrom(map, Side::Bottom, paper), width, height);
    QList<bool> points;
    points.reserve(qsizetype(width) * height);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const Range &row = rows.at(y), &column = columns.at(x);
            const bool inside = x >= row.from && x <= row.to && y >= column.from && y <= column.to;
            // Когато листът е малко крив, редът минава полегато през горния му
            // ръб и не го забелязва: "само маса". Тогава се вярва на колоната,
            // която го пресича почти отвесно и вижда и двата му ръба.
            const bool sure = row.closed || column.closed;
            points << (inside && (sure || !(row.onlyDesk || column.onlyDesk)));
        }
    }
    return points;
}

} // namespace

Sheet SheetFinder::find(const QImage &photo)
{
    const Sheet whole{photo.rect(), photo};
    const int shortEdge = std::min(photo.width(), photo.height()), longEdge = std::max(photo.width(), photo.height());
    // Твърде малка снимка или дълга лента - не е страница. А от лентата в
    // намаленото копие остават само няколко реда и няма в какво да се търси.
    if (shortEdge < 100 || longEdge > shortEdge * 10)
        return whole;
    const QImage gray = photo.convertToFormat(QImage::Format_Grayscale8);
    const double scale = std::min(1.0, double(kMapEdge) / longEdge);
    const QImage map = gray.scaled(qRound(gray.width() * scale), qRound(gray.height() * scale), Qt::IgnoreAspectRatio,
                                   Qt::SmoothTransformation)
                           .convertToFormat(QImage::Format_Grayscale8);
    const int width = map.width(), height = map.height();
    const int paper = paperLevel(map);
    const QList<bool> onSheet = sheetPoints(map, paper);
    const qsizetype count = onSheet.count(true);
    if (count * 100 > onSheet.size() * 97 || count * 100 < onSheet.size() * 5)
        return whole; // няма какво да се маха или останалото е твърде малко, за да е страница

    QRect box; // около листа, в намаленото копие
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            if (onSheet.at(qsizetype(y) * width + x))
                box |= QRect(x, y, 1, 1);
        }
    }

    Sheet sheet;
    const auto inPhoto = [scale](int v) { return int(std::floor(v / scale)); };
    sheet.box = QRect(QPoint(inPhoto(box.left()), inPhoto(box.top())),
                      QPoint(inPhoto(box.right() + 1) - 1, inPhoto(box.bottom() + 1) - 1))
                & gray.rect();
    sheet.image = gray.copy(sheet.box);
    // Крив лист в прав правоъгълник: по ъглите е останала маса.
    for (int y = 0; y < sheet.image.height(); ++y) {
        uchar *row = sheet.image.scanLine(y);
        const int mapY = std::min(height - 1, int((y + sheet.box.top()) * scale));
        for (int x = 0; x < sheet.image.width(); ++x) {
            const int mapX = std::min(width - 1, int((x + sheet.box.left()) * scale));
            if (!onSheet.at(qsizetype(mapY) * width + mapX))
                row[x] = uchar(paper);
        }
    }
    return sheet;
}
