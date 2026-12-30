#include "skippedtext.h"

#include "inkmap.h"

#include <QSet>

#include <algorithm>
#include <cmath>

namespace {

// Местата са твърде много, за да са подминат текст - това е картинка.
constexpr int kMostPlaces = 100;

int widthOfOverlap(int fromA, int toA, int fromB, int toB)
{
    return std::min(toA, toB) - std::max(fromA, fromB) + 1;
}

// На един ред ли са: застъпват ли се на височина поне наполовина.
bool sameRow(const QRect &a, const QRect &b)
{
    return widthOfOverlap(a.top(), a.bottom(), b.top(), b.bottom()) * 2 >= std::min(a.height(), b.height());
}

bool sameColumn(const QRect &a, const QRect &b)
{
    return widthOfOverlap(a.left(), a.right(), b.left(), b.right()) > 0;
}

// Празното място между двама съседи на един ред. Под нула - застъпват се.
int gapBetween(const QRect &a, const QRect &b)
{
    return std::max(a.left(), b.left()) - std::min(a.right(), b.right()) - 1;
}

// Тъмно поле със светли букви, например етикетът "Пример". Познава се по ръба:
// тъмен е от четирите страни, а при обикновените букви там има хартия. Самата
// едра буква "Е" не е такава, защото полето е по-широко, отколкото високо.
bool isDarkLabel(const InkMap &ink, const QRect &box)
{
    const int in = box.height() / 8; // малко навътре: листът може да е леко наклонен
    const QRect edge = box.adjusted(in, in, -in, -in);
    const auto isDark = [&ink](const QRect &side) { return ink.count(side) * 10 >= side.width() * side.height() * 9; };
    return box.width() * 2 >= box.height() * 3 && isDark(QRect(edge.topLeft(), QSize(edge.width(), 1)))
        && isDark(QRect(edge.bottomLeft(), QSize(edge.width(), 1))) && isDark(QRect(edge.topLeft(), QSize(1, edge.height())))
        && isDark(QRect(edge.topRight(), QSize(1, edge.height())));
}

bool isDarkLabel(const QImage &gray, const QRect &box)
{
    const int around = box.height() / 2;
    const QRect area = box.adjusted(-around, -around, around, around) & gray.rect();
    return isDarkLabel(InkMap(gray.copy(area), box.height()), box.translated(-area.topLeft()));
}

bool hasLetters(const OcrWord &word)
{
    return OcrWords::letterCount(word.text) > 0;
}

// Има ли прочетена дума между две букви от един ред.
bool isWordBetween(const QList<OcrWord> &words, const QRect &left, const QRect &right)
{
    return std::any_of(words.begin(), words.end(), [&left, &right](const OcrWord &w) {
        const int x = w.box.center().x();
        return x > left.right() && x < right.left() && sameRow(w.box, right) && hasLetters(w);
    });
}

// Букви, които стоят една до друга на един ред.
struct Group
{
    QRect letters;
    QRect last; // най-дясната буква: при крив лист редът се изкачва и важи само тя
    QRect box;  // буквите заедно с точките, запетаите и тиретата до тях
};

// words са прочетените думи: групата не прескача дума, за да не се забрави онова,
// което е от другата ѝ страна.
QList<Group> groupsOf(const InkMap &ink, int letter, const QList<OcrWord> &words)
{
    QList<QRect> blobs = ink.blobs();
    std::sort(blobs.begin(), blobs.end(), [](const QRect &a, const QRect &b) { return a.left() < b.left(); });
    QList<Group> groups;
    for (const QRect &blob : std::as_const(blobs)) {
        // Твърде ниско - знак, прашинка или точките в съдържанието. Твърде
        // голямо - картинка. (Номерът на глава може да е 5 пъти по-едър от текста,
        // а дългото и ниското е дума, чиито размити букви са се слели.)
        const bool wide = blob.width() > 8 * letter && blob.height() > 2 * letter;
        if (blob.height() * 3 < letter || blob.height() > 6 * letter || (wide && !isDarkLabel(ink, blob)))
            continue;
        const auto group = std::find_if(groups.begin(), groups.end(), [&](const Group &g) {
            const int widest = std::max({g.last.height(), blob.height(), letter * 3 / 4}) * 6 / 5; // повече от един интервал
            return sameRow(g.last, blob) && gapBetween(g.last, blob) < widest && !isWordBetween(words, g.last, blob);
        });
        if (group == groups.end()) {
            groups << Group{blob, blob, blob};
        } else {
            group->letters |= blob;
            group->last = blob;
            group->box |= blob;
        }
    }
    for (const QRect &blob : std::as_const(blobs)) {
        if (blob.height() * 3 >= letter || blob.width() > 2 * letter)
            continue;
        // Знакът е от групата, ако е до буква от нея - точките в съдържанието
        // не бива да я водят до другия край на реда.
        for (Group &g : groups) {
            if (g.letters.adjusted(-letter / 2, -letter / 4, letter / 2, letter / 4).contains(blob.center()))
                g.box |= blob;
        }
    }
    return groups;
}

// Как изглежда едно място на снимката.
struct Look
{
    double contrast = 0;  // с каква част мастилото е по-тъмно от хартията (0-1)
    double roughness = 1; // колко неравен е фонът: при текст е гладък, при снимка - не
};

Look lookAt(const QImage &gray, const InkMap &ink, const QRect &box, int letter)
{
    const QRect area = box.adjusted(-letter / 2, -letter / 2, letter / 2, letter / 2) & gray.rect();
    double inkSum = 0, paperSum = 0, paperSquares = 0;
    int inkPoints = 0, paperPoints = 0;
    for (int y = area.top(); y <= area.bottom(); ++y) {
        const uchar *row = gray.constScanLine(y);
        for (int x = area.left(); x <= area.right(); ++x) {
            if (ink.at(x, y)) {
                inkSum += row[x];
                ++inkPoints;
            } else if (!ink.at(x - 2, y) && !ink.at(x + 2, y) && !ink.at(x, y - 2) && !ink.at(x, y + 2)) { // без размития ръб
                paperSum += row[x];
                paperSquares += double(row[x]) * row[x];
                ++paperPoints;
            }
        }
    }
    if (inkPoints == 0 || paperPoints < letter)
        return {};
    const double paper = paperSum / paperPoints, difference = paper - inkSum / inkPoints;
    if (difference <= 0)
        return {};
    return Look{difference / paper, std::sqrt(std::max(0.0, paperSquares / paperPoints - paper * paper)) / difference};
}

// Колко тъмни са прочетените думи. Буквите от обратната страна на тънката
// хартия също личат, но са много по-бледи.
double usualContrast(const QImage &gray, const InkMap &ink, const QList<OcrWord> &words, int letter)
{
    QList<double> values;
    for (const OcrWord &word : words) {
        if (word.confidence > 80 && word.text.size() > 3)
            values << lookAt(gray, ink, word.box, letter).contrast;
    }
    if (values.isEmpty())
        return 0.4;
    std::nth_element(values.begin(), values.begin() + values.size() / 2, values.end());
    return values.at(values.size() / 2);
}

// Подрежда местата, както се чете: по редове, а в реда - отляво надясно.
void sortForReading(QList<QRect> *places)
{
    std::sort(places->begin(), places->end(), [](const QRect &a, const QRect &b) { return a.top() < b.top(); });
    for (qsizetype start = 0; start < places->size();) {
        const QRect first = places->at(start);
        qsizetype end = start + 1;
        while (end < places->size() && sameRow(first, places->at(end)))
            ++end;
        std::sort(places->begin() + start, places->begin() + end, [](const QRect &a, const QRect &b) { return a.left() < b.left(); });
        start = end;
    }
}

// Редът е от поредни думи с един и същ номер.
qsizetype lineStart(const QList<OcrWord> &words, qsizetype i)
{
    while (i > 0 && words.at(i - 1).line == words.at(i).line)
        --i;
    return i;
}

qsizetype lineEnd(const QList<OcrWord> &words, qsizetype i) // мястото след последната дума
{
    const int line = words.at(i).line;
    while (i < words.size() && words.at(i).line == line)
        ++i;
    return i;
}

QRect lineBox(const QList<OcrWord> &words, qsizetype i)
{
    QRect box;
    for (qsizetype k = lineStart(words, i), end = lineEnd(words, i); k < end; ++k)
        box |= words.at(k).box;
    return box;
}

// Най-близката дума в една посока.
struct Nearest
{
    qsizetype word = -1; // номерът ѝ в списъка, -1 = няма такава
    int distance = 0;

    void offer(qsizetype i, int d)
    {
        if (word < 0 || d <= distance) {
            word = i;
            distance = d;
        }
    }
};

// Думите около едно място.
struct Neighbours
{
    Nearest left, right;  // на същия ред
    Nearest above, below; // точно над и точно под него
    Nearest higher;       // някъде по-горе, дори и встрани
};

Neighbours neighboursOf(const QList<OcrWord> &words, const QRect &box)
{
    Neighbours near;
    for (qsizetype i = 0; i < words.size(); ++i) {
        const QRect other = words.at(i).box;
        if (sameRow(other, box)) {
            Nearest &side = other.center().x() < box.center().x() ? near.left : near.right;
            side.offer(i, gapBetween(other, box));
        } else if (other.center().y() < box.center().y()) {
            near.higher.offer(i, box.top() - other.bottom());
            if (sameColumn(other, box))
                near.above.offer(i, box.top() - other.bottom());
        } else if (sameColumn(other, box)) {
            near.below.offer(i, other.top() - box.bottom());
        }
    }
    return near;
}

// Преди коя дума идва мястото, което не е част от никой ред.
qsizetype placeBetweenLines(const QList<OcrWord> &words, const QRect &box, const Neighbours &near)
{
    qsizetype at = 0;
    if (near.above.word >= 0) {
        at = lineEnd(words, near.above.word);
        // Последният ред на абзаца може да е къс и да не е точно над мястото,
        // но то пак идва след него (номерът на страницата е в средата).
        const QRect column = lineBox(words, near.above.word);
        while (at < words.size() && lineBox(words, at).bottom() < box.top() && sameColumn(lineBox(words, at), column))
            at = lineEnd(words, at);
    } else if (near.below.word >= 0) {
        at = lineStart(words, near.below.word);
    } else if (near.higher.word >= 0) {
        at = lineEnd(words, near.higher.word); // бележка в полето
    }
    // Преди него са подминатите места от горните редове и вляво: така таблицата
    // излиза ред по ред, а не колона по колона.
    const auto isBefore = [&box](const QRect &other) {
        return sameRow(other, box) ? other.left() < box.left() : other.top() < box.top();
    };
    while (at < words.size() && words.at(at).skipped && isBefore(words.at(at).box))
        ++at;
    return at;
}

int newLine(const QList<OcrWord> &words)
{
    int line = 0;
    for (const OcrWord &word : words)
        line = std::max(line, word.line + 1);
    return line;
}

// На мястото вече има прочетени думи (known са номерата им), например половин
// дума. Остава по-пълното от двете четения.
void takeFuller(QList<OcrWord> *words, const QList<qsizetype> &known, const QList<OcrWord> &found)
{
    QString before, now;
    QRect knownPlace;
    for (qsizetype i : known) {
        before += words->at(i).text;
        knownPlace |= words->at(i).box;
    }
    for (const OcrWord &word : found)
        now += word.text;
    // Новото четене е по-пълно, ако съдържа старото. Само че буквата в повече
    // може да е и ръбът на съседната ("се" -> "сег"), затова се иска или да има
    // повече думи, или новата дума да е в речника. Дума встрани от старите
    // винаги значи по-пълно четене.
    const bool isKnown = std::all_of(found.begin(), found.end(), [](const OcrWord &w) { return w.sure && w.confidence >= 80; });
    const bool hasMore = std::any_of(found.begin(), found.end(), [&](const OcrWord &w) { return !knownPlace.contains(w.box.center()); });
    const bool same = now.contains(before);
    if (now == before || (!hasMore && (!same || (found.size() <= known.size() && !isKnown)))) {
        for (qsizetype i : known)
            (*words)[i].doubtful = words->at(i).doubtful || now != before; // ще реши второто четене
        return;
    }
    qsizetype at = known.first();
    const int line = words->at(at).line;
    for (auto i = known.crbegin(); i != known.crend(); ++i)
        words->removeAt(*i);
    for (OcrWord word : found) {
        word.line = line;
        word.doubtful = word.doubtful || !same;
        words->insert(at++, word);
    }
}

} // namespace

QList<QRect> SkippedText::find(const QImage &page, QList<OcrWord> *words)
{
    const QImage gray = page.convertToFormat(QImage::Format_Grayscale8);
    const int letter = OcrWords::usualHeight(*words, std::max(8, gray.height() / 70)); // без думи - около 70 реда на страница
    const InkMap all(gray, 2 * letter);
    InkMap unread = all;
    for (const OcrWord &word : std::as_const(*words))
        unread.erase(word.box.adjusted(-letter / 10, -letter / 3, letter / 10, letter / 3));

    const double faintest = usualContrast(gray, all, *words, letter) / 2;
    const QRect inside = gray.rect().adjusted(2, 2, -2, -2); // буквите в самия край на снимката са отрязани
    QList<QRect> places;
    QSet<qsizetype> halfRead;
    QSet<qsizetype> signs;
    const QList<Group> groups = groupsOf(unread, letter, *words);
    for (const Group &group : groups) {
        QRect box = group.box;
        if (group.letters.height() * 2 < letter || box.width() * 4 < letter)
            continue; // прашинка или остатък от буква
        const Look look = lookAt(gray, all, box, letter);
        if (look.contrast < faintest || look.roughness > 0.25)
            continue;
        const auto isTouching = [&box, letter](const OcrWord &w) { return sameRow(w.box, box) && gapBetween(w.box, box) * 5 <= letter; };
        // От "пъти:" може да е прочетено само ":". Такъв знак не е прочетена дума
        // и мястото се чете заедно с него.
        for (qsizetype i = 0; i < words->size() && box.width() > letter; ++i) {
            const OcrWord &sign = words->at(i);
            if (!hasLetters(sign) && !sign.skipped && isTouching(sign)) {
                box |= sign.box;
                signs << i;
            }
        }
        const auto word = std::find_if(words->begin(), words->end(), [&](const OcrWord &w) {
            return isTouching(w) && !box.contains(w.box.center());
        });
        if (word != words->end()) { // залепено е за прочетена дума
            word->box |= box;
            const bool wholeLetter = box.width() * 3 > letter; // навън е цяла буква, а не само ръбът на крайната
            if (wholeLetter && word->skipped)
                word->doubtful = true; // вече е четена и отделно - остава второто четене
            else if (wholeLetter)
                halfRead << word - words->begin();
        } else if (inside.contains(box)) {
            places << box;
        }
    }
    for (qsizetype i : std::as_const(halfRead))
        places << words->at(i).box;
    if (places.size() > kMostPlaces)
        return {};
    for (qsizetype i = words->size() - 1; i >= 0; --i) {
        if (signs.contains(i))
            words->removeAt(i);
    }
    sortForReading(&places);
    return places;
}

QImage SkippedText::listOf(const QImage &page, const QList<QRect> &places, QList<QRect> *rows)
{
    constexpr int kPaper = 245;
    const QImage gray = page.convertToFormat(QImage::Format_Grayscale8);
    QList<QImage> crops;
    int width = 0, height = 0;
    rows->clear();
    for (const QRect &place : places) {
        const bool label = isDarkLabel(gray, place);
        // Около буквите остава малко хартия, за да не се отрежат размитите им
        // ръбове. От етикета се взема само вътрешността.
        const int margin = label ? -1 - place.height() / 12 : 2 + place.height() / 8;
        const QRect box = place.adjusted(-margin, -margin, margin, margin) & gray.rect();
        crops << gray.copy(box);
        if (label)
            crops.last().invertPixels(); // светлите букви върху тъмно стават тъмни върху светло
        *rows << place.translated(-box.topLeft());
        width = std::max(width, box.width());
        height = std::max(height, box.height());
    }
    const int space = std::max(10, height); // празното около редовете
    int bottom = space;
    for (const QImage &crop : std::as_const(crops))
        bottom += crop.height() + space;

    QImage list(width + 2 * space, bottom, QImage::Format_Grayscale8);
    list.fill(kPaper);
    int top = space;
    for (qsizetype i = 0; i < crops.size(); ++i) {
        const QImage &crop = crops.at(i);
        (*rows)[i].translate(space, top);
        // Хартията навсякъде става еднакво светла, дори мястото да е в сянка
        // или в сива рамка - иначе границата между двете се чете като буква.
        QList<int> points;
        for (int y = 0; y < crop.height(); ++y)
            for (int x = 0; x < crop.width(); ++x)
                points << crop.constScanLine(y)[x];
        std::nth_element(points.begin(), points.begin() + points.size() * 3 / 4, points.end());
        const int paper = std::max(1, points.at(points.size() * 3 / 4));
        for (int y = 0; y < crop.height(); ++y) {
            const uchar *from = crop.constScanLine(y);
            uchar *to = list.scanLine(top + y) + space;
            for (int x = 0; x < crop.width(); ++x)
                to[x] = uchar(std::min(kPaper, from[x] * kPaper / paper));
        }
        top += crop.height() + space;
    }
    return list;
}

void SkippedText::insert(QList<OcrWord> *words, const QRect &place, QList<OcrWord> found)
{
    QList<qsizetype> known;
    for (qsizetype i = 0; i < words->size(); ++i) {
        if (!words->at(i).skipped && place.contains(words->at(i).box.center()))
            known << i;
    }
    if (!known.isEmpty()) {
        if (!found.isEmpty())
            takeFuller(words, known, found);
        return;
    }
    if (found.isEmpty()) {
        found << OcrWord();
        found.first().box = place;
    }

    const Neighbours near = neighboursOf(*words, place);
    const auto isClose = [&place](const Nearest &side) { // по-голямо празно място значи друга колона
        return side.word >= 0 && side.distance < 3 * place.height();
    };
    qsizetype at = 0;
    int line = 0;
    if (isClose(near.left)) {
        at = near.left.word + 1;
        line = words->at(near.left.word).line;
    } else if (isClose(near.right)) {
        at = near.right.word;
        line = words->at(near.right.word).line;
    } else {
        at = placeBetweenLines(*words, place, near);
        line = newLine(*words);
    }
    for (OcrWord &word : found) {
        word.line = line;
        word.skipped = true;
        words->insert(at++, word);
    }
}

void SkippedText::complete(QList<OcrWord> *words, const QImage &page, const Reader &read)
{
    const QList<QRect> places = find(page, words);
    if (places.isEmpty())
        return;
    QList<QRect> rows;
    const QList<OcrWord> all = read(listOf(page, places, &rows));
    for (qsizetype i = 0; i < places.size(); ++i) {
        const QRect &place = places.at(i), &row = rows.at(i);
        QList<OcrWord> found;
        for (OcrWord word : all) {
            if (!row.contains(word.box.center()))
                continue;
            word.box.translate(place.topLeft() - row.topLeft());
            found << word;
        }
        // Знаците между думите остават ("30 : 2"), а в двата края са прашинки
        // или остатъци от черти.
        while (!found.isEmpty() && !hasLetters(found.last()))
            found.removeLast();
        while (!found.isEmpty() && !hasLetters(found.first()))
            found.removeFirst();
        insert(words, place, found);
    }
    // И сега може да е прочетена само част от някое място. Остатъкът се записва
    // без текст, за да не изчезне мълчаливо.
    const QList<QRect> rest = find(page, words);
    for (const QRect &place : rest)
        insert(words, place, {});
}
