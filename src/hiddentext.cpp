#include "hiddentext.h"

#include <algorithm>

namespace {

// Мерките са в части от височината на обикновена дума (letter).
constexpr double kSmallestBlot = 0.9;  // по-тясното е точка от списък или черта
constexpr double kSmallestGlare = 1.2; // по-тясното е обикновен интервал
constexpr double kReach = 1.2;         // толкова близо до края на реда трябва да започва петното
constexpr double kTouching = 0.2;      // половин интервал: петното опира в думата

constexpr double kDark = 0.86; // тъмно е онова, което е поне с 14 % по-тъмно от хартията

constexpr int kWhite = 253; // толкова светла е точка, в която камерата е заслепена

// Нивото, под което са percent процента от точките.
int levelOf(QList<int> points, int percent)
{
    if (points.isEmpty())
        return 0;
    const auto at = points.begin() + (points.size() - 1) * percent / 100;
    std::nth_element(points.begin(), at, points.end());
    return *at;
}

// Едно отвесно резенче от реда, широко 1 точка.
struct Slice
{
    double dark = 0;  // каква част от него е тъмна (0-1)
    double white = 0; // каква част е заслепена
    int solid = 0;    // най-дългата тъмна поредица без прекъсване, в точки
};

QList<Slice> slicesOf(const QImage &gray, const QRect &box, double darkest)
{
    QList<Slice> slices(box.width());
    QList<int> streak(box.width(), 0); // тъмните точки поред, които стигат до текущата
    for (int y = box.top(); y <= box.bottom(); ++y) {
        const uchar *row = gray.constScanLine(y);
        for (int x = box.left(); x <= box.right(); ++x) {
            Slice &slice = slices[x - box.left()];
            const bool dark = row[x] < darkest;
            int &length = streak[x - box.left()];
            length = dark ? length + 1 : 0;
            slice.solid = std::max(slice.solid, length);
            slice.dark += dark ? 1 : 0;
            slice.white += row[x] >= kWhite ? 1 : 0;
        }
    }
    for (Slice &slice : slices) {
        slice.dark /= box.height();
        slice.white /= box.height();
    }
    return slices;
}

// Най-дългата поредица от резенчета, за които важи isCovered. from > to = няма.
struct Run
{
    int from = 0, to = -1;
    int width() const { return to - from + 1; }
};

template <typename Condition>
Run longestRun(const QList<Slice> &slices, Condition isCovered)
{
    Run longest;
    for (int start = 0; start < slices.size(); ++start) {
        int end = start;
        while (end < slices.size() && isCovered(slices.at(end)))
            ++end;
        if (end - start > longest.width())
            longest = Run{start, end - 1};
        start = end;
    }
    return longest;
}

class Finder
{
public:
    Finder(QList<OcrWord> *words, const QImage &page)
        : m_words(*words)
        , m_gray(page.convertToFormat(QImage::Format_Grayscale8))
        , m_letter(OcrWords::usualHeight(*words, 0))
    {
    }

    void mark();

private:
    QList<int> pointsIn(const QRect &box) const;
    int paperIn(const QRect &word) const;
    bool isInverted(const QRect &word) const;
    bool isBlotted(const QRect &word, int paper) const;
    bool isGlare(const QRect &cover, int paper) const;
    bool isTall(const QRect &cover, int paper) const;
    QRect coverIn(const QRect &space, int paper) const;
    void markLine(qsizetype start, qsizetype end);
    void hide(qsizetype at, int line, const QRect &cover, qsizetype left, qsizetype right);

    QList<OcrWord> &m_words;
    const QImage m_gray;
    const int m_letter;
    QRect m_text; // докъде стига текстът на страницата - след това е бялото поле
};

QList<int> Finder::pointsIn(const QRect &box) const
{
    const QRect inside = box & m_gray.rect();
    QList<int> points;
    points.reserve(qsizetype(inside.width()) * inside.height());
    for (int y = inside.top(); y <= inside.bottom(); ++y)
        for (int x = inside.left(); x <= inside.right(); ++x)
            points << m_gray.constScanLine(y)[x];
    return points;
}

// Колко светла е хартията точно при тази дума - вижда се между буквите ѝ. По-далеч
// може да е друга: листът е по-тъмен в краищата, а каретата са оцветени.
int Finder::paperIn(const QRect &word) const
{
    const int around = m_letter / 4;
    return levelOf(pointsIn(word.adjusted(-around, -around, around, around)), 85);
}

// Светли букви върху тъмно, например заглавният ред на таблица. При обикновената
// дума, дори с петно върху нея, повечето точки са хартия, а тук - тъмното.
bool Finder::isInverted(const QRect &word) const
{
    const int around = m_letter / 4;
    const QList<int> points = pointsIn(word.adjusted(-around, -around, around, around));
    const int light = levelOf(points, 95);
    return std::count_if(points.begin(), points.end(), [light](int value) { return value * 4 < light * 3; }) * 10 > points.size() * 6;
}

// Върху прочетената дума има плътно петно. Щом скрива буквите, то е тъмно поне
// колкото тях, и то навсякъде, а между чертите на буквите е по-светло дори когато
// са размазани.
bool Finder::isBlotted(const QRect &word, int paper) const
{
    const QRect box = word & m_gray.rect();
    const int ink = levelOf(pointsIn(box), 5);
    const double nearInk = ink + 0.2 * (paper - ink);
    const double size = std::max(m_letter, box.height() / 2); // чертите на едрата цифра също са дебели
    const Run solid = longestRun(slicesOf(m_gray, box, nearInk), [size](const Slice &s) { return s.solid >= 0.65 * size; });
    return solid.width() >= kSmallestBlot * size;
}

// Напълно бяло, а хартията наоколо не е. Ако и тя е заслепена (пресветена
// снимка), не може да се каже.
bool Finder::isGlare(const QRect &cover, int paper) const
{
    const QRect area = cover.adjusted(-4 * m_letter, -2 * m_letter, 4 * m_letter, 2 * m_letter) & m_gray.rect();
    const auto isPaper = [this, paper](int x, int y) { return m_gray.rect().contains(x, y) && m_gray.constScanLine(y)[x] * 10 >= paper * 9; };
    int all = 0, white = 0;
    for (int y = area.top(); y <= area.bottom(); ++y) {
        for (int x = area.left(); x <= area.right(); ++x) {
            // Само чистата хартия - до буквите тя е по-тъмна.
            if (cover.contains(x, y) || !isPaper(x, y) || !isPaper(x - 3, y) || !isPaper(x + 3, y) || !isPaper(x, y - 3) || !isPaper(x, y + 3))
                continue;
            ++all;
            white += m_gray.constScanLine(y)[x] >= kWhite ? 1 : 0;
        }
    }
    return all > 0 && white * 10 < all * 8;
}

// Продължава далеч над и под реда: картинка до текста, сянка или ръбът на листа.
// Гледа се на няколко места, защото петното може да опира в буквите от съседния ред.
bool Finder::isTall(const QRect &cover, int paper) const
{
    for (int part = 1; part < 6; ++part) {
        const int x = cover.left() + cover.width() * part / 6;
        int top = cover.top(), bottom = cover.bottom();
        while (top > 0 && m_gray.constScanLine(top - 1)[x] < paper * kDark)
            --top;
        while (bottom + 1 < m_gray.height() && m_gray.constScanLine(bottom + 1)[x] < paper * kDark)
            ++bottom;
        if (bottom - top + 1 <= cover.height() + 2 * m_letter)
            return false;
    }
    return true;
}

// Закритата част от място, на което трябва да има само хартия.
QRect Finder::coverIn(const QRect &space, int paper) const
{
    const QRect box = space & m_gray.rect();
    if (box.width() < kSmallestBlot * m_letter || box.height() < 2)
        return {};
    const QList<Slice> slices = slicesOf(m_gray, box, paper * kDark);
    const auto placeOf = [&box](const Run &run) { return QRect(box.left() + run.from, box.top(), run.width(), box.height()); };
    // Петното рядко покрива цялата височина на реда, а краищата му са закръглени.
    Run dark = longestRun(slices, [](const Slice &s) { return s.dark >= 0.6; });
    if (dark.width() >= kSmallestBlot * m_letter) {
        while (dark.from > 0 && slices.at(dark.from - 1).dark >= 0.2)
            --dark.from;
        while (dark.to + 1 < slices.size() && slices.at(dark.to + 1).dark >= 0.2)
            ++dark.to;
        return placeOf(dark);
    }
    const Run white = longestRun(slices, [](const Slice &s) { return s.white >= 0.95; });
    return white.width() >= kSmallestGlare * m_letter && isGlare(placeOf(white), paper) ? placeOf(white) : QRect();
}

// Записва закрито място между думите left и right (-1 = няма такава).
void Finder::hide(qsizetype at, int line, const QRect &cover, qsizetype left, qsizetype right)
{
    const bool isRead = std::any_of(m_words.cbegin(), m_words.cend(), [&cover](const OcrWord &w) { return !w.text.isEmpty() && w.box.contains(cover.center()); });
    if (isRead)
        return; // дума от друг ред, например едрият номер на главата
    const bool touchesLeft = left >= 0 && cover.left() - m_words.at(left).box.right() - 1 <= kTouching * m_letter;
    const bool touchesRight = right >= 0 && m_words.at(right).box.left() - cover.right() - 1 <= kTouching * m_letter;
    if (!touchesLeft && !touchesRight) {
        OcrWord hidden;
        hidden.box = cover;
        hidden.line = line;
        hidden.skipped = true;
        m_words.insert(at, hidden);
        return;
    }
    // Ако опира и в двете, рамките им се застъпват върху петното. Така програмата
    // разбира, че то е едно, и пита веднъж.
    for (qsizetype i : {touchesLeft ? left : -1, touchesRight ? right : -1}) {
        if (i >= 0) {
            m_words[i].box |= cover;
            m_words[i].covered = true;
        }
    }
}

// Думите от start до end (без него) са един ред.
void Finder::markLine(qsizetype start, qsizetype end)
{
    const int line = m_words.at(start).line;
    QList<int> papers;
    for (qsizetype i = start; i < end; ++i) {
        const OcrWord &word = m_words.at(i);
        if (!word.text.isEmpty() && isInverted(word.box))
            return;
        papers << paperIn(word.box);
    }
    for (qsizetype i = start; i < end; ++i) {
        OcrWord &word = m_words[i];
        if (word.text.isEmpty() || !isBlotted(word.box, papers.at(i - start)))
            continue;
        if (OcrWords::letterCount(word.text) > 0) {
            word.covered = true;
        } else { // самото петно е прочетено като знак
            word.text.clear();
            word.skipped = true;
        }
    }
    // Отзад напред, за да не се разместват номерата при вмъкване.
    const auto coverAtEnd = [this](const QRect &space, int paper) {
        const QRect cover = coverIn(space, paper);
        return isTall(cover, paper) ? QRect() : cover;
    };
    const QRect last = m_words.at(end - 1).box, first = m_words.at(start).box;
    const QRect after = coverAtEnd(QRect(QPoint(last.right() + 1, last.top()), QPoint(m_text.right(), last.bottom())), papers.last());
    if (!after.isEmpty() && after.left() - last.right() < kReach * m_letter)
        hide(end, line, after, end - 1, -1);
    for (qsizetype i = end - 1; i > start; --i) {
        const QRect a = m_words.at(i - 1).box, b = m_words.at(i).box;
        const QRect space(QPoint(a.right() + 1, std::min(a.top(), b.top())), QPoint(b.left() - 1, std::max(a.bottom(), b.bottom())));
        const QRect cover = coverIn(space, std::min(papers.at(i - 1 - start), papers.at(i - start)));
        if (!cover.isEmpty())
            hide(i, line, cover, i - 1, i);
    }
    const QRect before = coverAtEnd(QRect(QPoint(m_text.left(), first.top()), QPoint(first.left() - 1, first.bottom())), papers.first());
    if (!before.isEmpty() && first.left() - before.right() < kReach * m_letter)
        hide(start, line, before, -1, start);
}

void Finder::mark()
{
    for (const OcrWord &word : std::as_const(m_words))
        m_text |= word.box;
    for (qsizetype end = m_words.size(); end > 0;) {
        qsizetype start = end - 1;
        while (start > 0 && m_words.at(start - 1).line == m_words.at(start).line)
            --start;
        markLine(start, end);
        end = start;
    }
}

} // namespace

void HiddenText::mark(QList<OcrWord> *words, const QImage &page)
{
    Finder(words, page).mark();
}
