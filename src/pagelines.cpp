#include "pagelines.h"

#include "inkmap.h"

#include <algorithm>
#include <iterator>

namespace {

// Правите черти в едната посока: водоравните (across) или отвесните.
// letter е височината на обикновената буква, а boxes - къде е всяка черта.
InkMap rulesOf(const InkMap &ink, bool across, int letter, QList<QRect> *boxes)
{
    const int lines = across ? ink.height() : ink.width(), length = across ? ink.width() : ink.height();
    const int thickest = std::max(4, letter / 3);
    // i е мястото по дължината на чертата, а line - на кой ред от точки е.
    const auto isInk = [&ink, across](int line, int i) { return across ? ink.at(i, line) : ink.at(line, i); };
    const auto isThick = [&isInk, thickest](int line, int i) {
        int from = line, to = line;
        while (to - from < thickest && isInk(from - 1, i))
            --from;
        while (to - from < thickest && isInk(to + 1, i))
            ++to;
        return to - from >= thickest;
    };

    // Късите прави отсечки. Наклонената черта (листът никога не е съвсем
    // изправен) е стълба от много такива отсечки, всяка с една точка по-надолу.
    InkMap bars(ink.width(), ink.height());
    for (int line = 0; line < lines; ++line) {
        for (int i = 0; i < length; ++i) {
            const int start = i;
            int thick = 0; // къде чертата е дебела - там я пресича буква или друга черта
            for (; isInk(line, i); ++i)
                thick += isThick(line, i) ? 1 : 0;
            const int size = i - start;
            if (size >= letter && thick * 3 < size)
                bars.add(across ? QRect(start, line, size, 1) : QRect(line, start, 1, size));
        }
    }
    // Черта е само онова, което от край до край е дълго, право и тънко. Късите
    // отсечки са части от букви. Едрите букви на корицата също имат дълги части
    // (горната на "Т"), но те са по-дебели от 1/25 от дължината си.
    const QList<QRect> found = bars.blobs();
    for (const QRect &rule : found) {
        const int size = across ? rule.width() : rule.height(), rise = across ? rule.height() : rule.width();
        const bool straight = rise <= thickest + size / 12; // до около 5 градуса наклон
        if (size < 4 * letter || !straight || bars.count(rule) * 25 > size * size)
            bars.erase(rule);
        else
            *boxes << rule;
    }
    return bars;
}

QRect boxOf(const QList<QRect> &row)
{
    QRect box;
    for (const QRect &dot : row)
        box |= dot;
    return box;
}

// Редовете от точки или тирета: много ниски петна на една височина.
QList<QList<QRect>> dotRowsOf(const InkMap &ink, int letter)
{
    QList<QRect> dots = ink.blobs();
    dots.removeIf([letter](const QRect &blob) { return blob.height() * 3 > letter; });
    std::sort(dots.begin(), dots.end(), [](const QRect &a, const QRect &b) { return a.left() < b.left(); });
    QList<QList<QRect>> rows, open; // намерените редове и онези, които още може да продължат надясно
    const auto isLong = [letter](const QList<QRect> &row) { return row.last().right() - row.first().left() >= 3 * letter; };
    for (const QRect &dot : std::as_const(dots)) {
        open.removeIf([&](const QList<QRect> &row) {
            if (dot.left() - row.last().right() < letter)
                return false;
            if (isLong(row)) // по-късите са многоточие, тире или прашинки
                rows << row;
            return true;
        });
        const auto row = std::find_if(open.begin(), open.end(), [&dot, letter](const QList<QRect> &r) {
            return std::abs(dot.center().y() - r.last().center().y()) <= std::max(1, letter / 8);
        });
        if (row == open.end())
            open << QList<QRect>{dot};
        else
            *row << dot;
    }
    std::copy_if(open.cbegin(), open.cend(), std::back_inserter(rows), isLong);
    // Върху тъмно поле със светли букви дупките на "о" и "а" също са ниски
    // петна на една височина. Там почти всичко наоколо е тъмно.
    rows.removeIf([&ink, letter](const QList<QRect> &row) {
        const QRect around = boxOf(row).adjusted(0, -letter / 2, 0, letter / 2);
        return ink.count(around) * 2 > around.width() * around.height();
    });
    return rows;
}

// Замазва чертите с цвета на хартията до тях: над и под водоравните, отляво и
// отдясно на отвесните.
void paintOver(QImage *gray, const InkMap &lines, bool across)
{
    const int columns = across ? lines.width() : lines.height(), length = across ? lines.height() : lines.width();
    const auto isLine = [&lines, across](int column, int i) { return across ? lines.at(column, i) : lines.at(i, column); };
    const auto point = [gray, across](int column, int i) -> uchar & {
        return across ? gray->scanLine(i)[column] : gray->scanLine(column)[i];
    };
    for (int column = 0; column < columns; ++column) {
        for (int i = 0; i < length; ++i) {
            const int start = i;
            while (isLine(column, i))
                ++i;
            if (i == start)
                continue;
            // Ръбът на чертата е размит: по една точка от двете страни също се замазва.
            const int from = std::max(0, start - 1), to = std::min(length - 1, i);
            const uchar paper = std::max(point(column, std::max(0, from - 1)), point(column, std::min(length - 1, to + 1)));
            for (int k = from; k <= to; ++k)
                point(column, k) = paper;
        }
    }
}

} // namespace

QImage PageLines::erased(const QImage &page, QList<QRect> *lines)
{
    QImage gray = page.convertToFormat(QImage::Format_Grayscale8);
    const int letter = std::max(8, gray.height() / 70); // на страница има около 70 реда
    const InkMap ink(gray, 2 * letter);
    // Първо се намират всички и чак после се замазват: чертите се пресичат.
    QList<QRect> found;
    InkMap across = rulesOf(ink, true, letter, &found);
    const InkMap down = rulesOf(ink, false, letter, &found);
    const QList<QList<QRect>> dotRows = dotRowsOf(ink, letter);
    for (const QList<QRect> &row : dotRows) {
        for (const QRect &dot : row)
            across.add(dot);
        found << boxOf(row);
    }
    paintOver(&gray, across, true);
    paintOver(&gray, down, false);
    if (lines)
        *lines = found;
    return gray;
}
