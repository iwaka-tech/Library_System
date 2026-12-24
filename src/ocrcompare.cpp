#include "ocrcompare.h"

#include <QHash>
#include <QRegularExpression>
#include <QStringList>

#include <algorithm>
#include <functional>
#include <numeric>
#include <optional>

namespace {

// Под тази увереност вторият четец сам не е сигурен и не бива да оспорва наша сигурна дума.
constexpr double kSecondUnsure = 60;
// Над нея мрежата почти не греши. Вярваме ѝ без въпрос само ако има и втори свидетел.
constexpr double kNetworkSure = 90;
constexpr double kOursSure = 85;

// Букви, които изглеждат еднакво в двете азбуки: латинската и срещу нея българската.
const QString kLatinTwins = QStringLiteral("aceopxykmABCEHKMOPTXY");
const QString kCyrillicTwins = QStringLiteral("асеорхукмАВСЕНКМОРТХУ");

QChar swapped(QChar c, const QString &from, const QString &to)
{
    const qsizetype i = from.indexOf(c);
    return i < 0 ? c : to.at(i);
}

bool isCyrillic(QChar c)
{
    return c.script() == QChar::Script_Cyrillic;
}

bool isLatin(QChar c)
{
    return c.script() == QChar::Script_Latin;
}

QString digitsOf(const QString &text)
{
    QString digits;
    for (QChar c : text)
        if (c.isDigit())
            digits += c;
    return digits;
}

qsizetype letterCount(const QString &text)
{
    return std::count_if(text.begin(), text.end(), [](QChar c) { return c.isLetterOrNumber(); });
}

QString joined(const QList<OcrWord> &words)
{
    QStringList texts;
    for (const OcrWord &w : words)
        texts << w.text;
    return texts.join(QLatin1Char(' '));
}

// Вторият прочит на Tesseract за същите думи (вж. OcrWord::other).
QString joinedOther(const QList<OcrWord> &words)
{
    QStringList texts;
    for (const OcrWord &w : words) {
        const QString text = w.other.isEmpty() ? w.text : w.other;
        // Няколко наши думи може да са една от другия прочит - тогава other се повтаря.
        if (w.other.isEmpty() || texts.isEmpty() || texts.last() != text)
            texts << text;
    }
    return texts.join(QLatin1Char(' '));
}

double weakest(const QList<OcrWord> &words)
{
    return std::accumulate(words.begin(), words.end(), 100.0,
                           [](double lowest, const OcrWord &w) { return std::min(lowest, w.confidence); });
}

QRect boxOf(const QList<OcrWord> &words)
{
    return std::accumulate(words.begin(), words.end(), QRect(), [](const QRect &box, const OcrWord &w) { return box.united(w.box); });
}

// Поправя очевидните грешки в дума на втория четец:
//  - буква от едната азбука сред букви от другата ("cърце" с латинско c);
//  - буквата "о" в число или сама за себе си - това е нула ("о,9");
//  - сама "й" - това е "ѝ".
QString tidied(const QString &text)
{
    bool cyrillic = false, latin = false; // има ли букви, които ги има САМО в едната азбука
    for (QChar c : text) {
        cyrillic = cyrillic || (isCyrillic(c) && !kCyrillicTwins.contains(c));
        latin = latin || (isLatin(c) && !kLatinTwins.contains(c));
    }
    QString result = cyrillic && !latin ? OcrCompare::inCyrillic(text) : latin && !cyrillic ? OcrCompare::inLatin(text) : text;
    const QString core = OcrWords::core(result);
    if (core == QStringLiteral("й"))
        result.replace(QChar(u'й'), QChar(u'ѝ'));
    else if (core == QStringLiteral("о") || core == QStringLiteral("o"))
        result.replace(core, QStringLiteral("0"));
    static const QRegularExpression zero(QStringLiteral("(?<=\\d)[оОoO]|[оОoO](?=[.,]\\d)"));
    return result.replace(zero, QStringLiteral("0"));
}

// Можем ли да разчитаме на нашия прочит?
bool isDependable(const QList<OcrWord> &ours)
{
    return std::all_of(ours.begin(), ours.end(), [](const OcrWord &w) { return !w.doubtful && (w.sure || w.confidence >= kOursSure); });
}

bool noneSure(const QList<OcrWord> &words)
{
    return std::none_of(words.begin(), words.end(), [](const OcrWord &w) { return w.sure; });
}

// Знаци, които Tesseract не е учен да разпознава - вместо тях той пише
// случайна буква ("№" става "Ne", а точката пред ред от списък - "е").
bool isSignWeCannotRead(const QString &ours, const QString &second)
{
    if (second.contains(QChar(u'№')) && digitsOf(ours) == digitsOf(second))
        return true;
    return (second == QStringLiteral("•") || second == QStringLiteral("·")) && ours.size() <= 2 && digitsOf(ours).isEmpty();
}

// Две от трите програми са съгласни: ИИ и вторият модел на Tesseract. Но ако
// нашата дума е от речника, тя не се сменя без въпрос. Цифра също не се появява
// и не изчезва без въпрос: "ч." и "4." си приличат.
bool secondModelAgrees(const QList<OcrWord> &ours, const QString &second)
{
    return noneSure(ours) && digitsOf(joined(ours)) == digitsOf(second)
           && OcrCompare::folded(joinedOther(ours)) == OcrCompare::folded(second);
}

// Какво влиза в текста без въпрос. nullopt = да реши човек.
using Settled = std::optional<QList<OcrWord>>;

// Нашият прочит е потвърден.
QList<OcrWord> confirmed(QList<OcrWord> ours)
{
    for (OcrWord &word : ours)
        word.doubtful = false;
    return ours;
}

// Прочитът на втория четец, поставен на мястото на нашия.
QList<OcrWord> replaced(const QList<OcrWord> &ours, QList<OcrWord> second)
{
    for (OcrWord &word : second) {
        word.line = ours.first().line;
        word.confidence = 100;
    }
    // Една дума срещу една: мястото е нашето, за да е редът равен.
    if (ours.size() == 1 && second.size() == 1)
        second.first().box = ours.first().box;
    return second;
}

// --- Когато вторият четец е Google -------------------------------------------

// Двата прочита са еднакви по букви. Как да се изпише думата?
// Тиретата, интервалите, кавичките и знаците са по-верни при Google (на част
// от тях Tesseract изобщо не е учен), затова се взема неговото изписване.
// Нашето остава в два случая:
//  1. Различава се само първата буква - главна или малка ("Кант"/"кант"). В
//     кирилицата двете изглеждат еднакво и Tesseract ги познава от изречението.
//  2. Различава се само азбуката: "KB" с латински или с български букви. От
//     снимката това не личи - нито за човек, нито за програма. Думи като "се"
//     познаваме ние (по речника и съседните думи), а съкращенията - Google.
bool preferOurSpelling(const QList<OcrWord> &ours, const QString &google)
{
    const QString text = joined(ours);
    const bool sure = std::all_of(ours.begin(), ours.end(), [](const OcrWord &w) { return w.sure; });
    const QString o = OcrCompare::inCyrillic(text), g = OcrCompare::inCyrillic(google);
    if (o != g)
        return sure && o.mid(1) == g.mid(1) && o.left(1).toLower() == g.left(1).toLower();
    const auto letters = std::count_if(text.begin(), text.end(), [](QChar c) { return c.isLetter(); });
    const bool cyrillic = std::any_of(text.begin(), text.end(), isCyrillic);
    return sure || letters <= 1 || (cyrillic && text != text.toUpper());
}

Settled settleWithGoogle(const QList<OcrWord> &ours, const QList<OcrWord> &google)
{
    const QString o = joined(ours), g = joined(google);
    const QString oFolded = OcrCompare::folded(o);
    if (oFolded == OcrCompare::folded(g))
        return oFolded.isEmpty() || preferOurSpelling(ours, g) ? confirmed(ours) : replaced(ours, google);
    if (isSignWeCannotRead(o, g))
        return replaced(ours, google);
    // Различни цифри: доза или година никога не се решава без човек.
    if (!digitsOf(o).isEmpty() && !digitsOf(g).isEmpty())
        return std::nullopt;
    if (secondModelAgrees(ours, g))
        return replaced(ours, google);
    // Google сам не е сигурен, а ние сме.
    if (weakest(google) < kSecondUnsure && isDependable(ours))
        return confirmed(ours);
    return std::nullopt;
}

// --- Когато вторият четец е невронната мрежа ----------------------------------
//
// Мрежата познава формата на буквите по-добре от Tesseract, но не знае думи и
// не гледа цялото изречение. Затова бърка предимно неща, които на снимката
// изглеждат еднакво: главна или малка буква, българска или латинска, "ъ" или
// "ь". При тях остава нашето. Мерено на 30 добри страници: при разлика само в
// главните букви прави сме ние 62 пъти, а мрежата 8; в азбуката - 72 и 13;
// при "ъ"/"ь" - 44 и 0. При други букви мрежата е права почти наполовина.

// Букви, които мрежата бърка с други: какво пише в книгата -> какво прочита.
// В курсив "т" се пише като "m", "и" - като "u", а "п" - като "n". Оттам идва
// "ст" вместо "cm" и "nо" вместо "по".
bool isSlip(QChar printed, QChar read)
{
    static const QHash<QChar, QString> slips{
        {u'm', QStringLiteral("т")}, {u'u', QStringLiteral("и")},  {u'n', QStringLiteral("п")},  {u'т', QStringLiteral("mt")},
        {u'и', QStringLiteral("u")}, {u'п', QStringLiteral("n")},  {u'н', QStringLiteral("n")},  {u'с', QStringLiteral("s")},
        {u'д', QStringLiteral("d")}, {u'з', QStringLiteral("3")},  {u'3', QStringLiteral("з")},  {u'о', QStringLiteral("0")},
        {u'0', QStringLiteral("оo")}, {u'ъ', QStringLiteral("ь")}, {u'ь', QStringLiteral("ъ")}, {u'ѝ', QStringLiteral("ий")},
    };
    return slips.value(printed.toLower()).contains(read.toLower());
}

// Прочитът на мрежата, в който обичайните ѝ грешки са поправени по нашия.
QString withoutSlips(QString network, const QString &ours)
{
    QString printed;
    for (QChar c : ours)
        if (c.isLetterOrNumber())
            printed += c;
    qsizetype at = 0;
    for (QChar &c : network) {
        if (!c.isLetterOrNumber())
            continue;
        if (at == printed.size())
            break;
        if (isSlip(printed.at(at), c))
            c = printed.at(at);
        ++at;
    }
    return network;
}

// Числата в текста със знаците между цифрите: "1,5" и "15" са различни.
QString numbersOf(const QString &folded)
{
    QString numbers;
    for (QChar c : folded)
        if (!c.isLetter())
            numbers += c;
    return numbers;
}

// Разбъркани главни и малки букви ("ОбрИВ") или дума само с главни насред
// обикновен ред. capitals = останалото на реда е с главни букви.
bool hasOddCase(const QString &text, bool capitals)
{
    QString letters;
    for (QChar c : text)
        if (c.isLetter())
            letters += c;
    if (letters.size() < 2)
        return false;
    if (letters == letters.toUpper())
        return !capitals;
    return capitals || letters.mid(1) != letters.mid(1).toLower();
}

// "ми" -> "м" + "и", ако мрежата е видяла две думи със същите букви. Tesseract
// понякога слепва думи, а мрежата почти никога не слага излишен интервал.
QList<OcrWord> splitLike(const OcrWord &word, const QList<OcrWord> &parts)
{
    QList<OcrWord> result;
    qsizetype from = 0;
    for (const OcrWord &part : parts) {
        OcrWord piece = word;
        piece.text = word.text.mid(from, part.text.size());
        piece.box = part.box;
        from += part.text.size();
        // "по-добре" и "18-22" не се делят при тирето.
        if (letterCount(piece.text) == 0 || piece.text.endsWith(QLatin1Char('-')) || piece.text.startsWith(QLatin1Char('-')))
            return {word};
        result << piece;
    }
    return from == word.text.size() ? result : QList<OcrWord>{word};
}

bool allSure(const QList<OcrWord> &words)
{
    return std::all_of(words.begin(), words.end(), [](const OcrWord &w) { return w.sure; });
}

// Нашите букви със знаците около думата от прочита на мрежата.
QString withSignsOf(const QString &network, const QString &ours)
{
    const QString letters = OcrWords::core(network);
    const qsizetype at = network.indexOf(letters);
    return network.left(at) + OcrWords::core(ours) + network.mid(at + letters.size());
}

// Двамата са прочели едни и същи букви. Изписването е нашето, освен ако:
QList<OcrWord> respelled(const QList<OcrWord> &ours, const QList<OcrWord> &network, bool capitals)
{
    // 1. някой е сгрешил интервала: "ми" е "м и", а "ст арите" е "старите"
    if (ours.size() == 1 && network.size() > 1)
        return confirmed(splitLike(ours.first(), network));
    const bool pieces = std::all_of(ours.begin(), ours.end(), [](const OcrWord &w) { return letterCount(w.text) > 0; });
    if (ours.size() > 1 && network.size() == 1 && pieces && !allSure(ours) && allSure(network)
        && !hasOddCase(network.first().text, capitals))
        return replaced(ours, network);
    if (ours.size() != 1 || network.size() != 1)
        return confirmed(ours);
    OcrWord word = ours.first();
    const OcrWord &other = network.first();
    const bool latin = std::any_of(word.text.begin(), word.text.end(), isLatin);
    if (word.confidence < kOursSure && !latin && hasOddCase(word.text, capitals) && !hasOddCase(other.text, capitals))
        word.text = other.text; // 2. главните букви при нас са разбъркани, а при мрежата - не
    else if (word.confidence < kOursSure && other.confidence >= kNetworkSure && letterCount(word.text) > 0)
        word.text = withSignsOf(other.text, word.text); // 3. за знаците около думата е сигурна само тя
    const QString marks = QStringLiteral(".,");
    if (word.text.size() > 1 && other.text.size() > 1 && marks.contains(word.text.back()) && marks.contains(other.text.back())
        && other.confidence >= std::max(kNetworkSure, word.confidence))
        word.text.back() = other.text.back(); // 4. точка или запетая накрая
    return confirmed({word});
}

Settled settleWithNetwork(const QList<OcrWord> &ours, const QList<OcrWord> &network, bool capitals)
{
    const bool dependable = isDependable(ours);
    const QString o = joined(ours), raw = joined(network), n = dependable ? withoutSlips(raw, o) : raw;
    const QString oFolded = OcrCompare::folded(o), nFolded = OcrCompare::folded(n);
    const double certainty = weakest(network);

    // "рН" не прилича на нищо друго, но Tesseract го чете като "рн" или "РН".
    if (OcrCompare::inLatin(OcrWords::core(raw)) == QStringLiteral("pH") && certainty >= kSecondUnsure) {
        QList<OcrWord> unit = replaced(ours, network);
        unit.first().text = OcrCompare::inLatin(raw);
        return unit;
    }
    if (oFolded == nFolded)
        return respelled(ours, network, capitals);
    if (isSignWeCannotRead(o, n))
        return replaced(ours, network);
    // Дребните знаци ° и % и тънкото l в "ml" мрежата понякога изпуска.
    static const QRegularExpression oftenLost(QStringLiteral("[°%]|(?<=^м)l$"));
    if (dependable && QString(oFolded).remove(oftenLost) == nFolded)
        return confirmed(ours);
    // Различни числа: доза или година никога не се решава без човек.
    const bool numbers = !digitsOf(o).isEmpty() || !digitsOf(n).isEmpty();
    if (!digitsOf(o).isEmpty() && !digitsOf(n).isEmpty() && numbersOf(oFolded) != numbersOf(nFolded))
        return std::nullopt;
    if (certainty >= kSecondUnsure && secondModelAgrees(ours, n)) {
        // Tesseract познава по-добре главните букви, а мрежата - кавичките и
        // интервалите. Ако главните са същите, вземаме прочита на мрежата.
        const QString other = joinedOther(ours);
        const auto lettersOf = [](const QString &text) { return OcrCompare::inLatin(OcrWords::core(text)).remove(QLatin1Char(' ')); };
        if (lettersOf(other) == lettersOf(raw))
            return replaced(ours, network);
        OcrWord word = ours.first();
        word.text = other;
        word.box = boxOf(ours);
        return confirmed({word});
    }

    // Вторият свидетел е речникът: едното е истинска дума, а другото - не.
    // (Една-две букви не доказват нищо: "Ми" е дума, но в книгата пише "V и".)
    const bool weDoubt = std::any_of(ours.begin(), ours.end(), [](const OcrWord &w) { return w.doubtful; });
    if (noneSure(ours) && allSure(network) && letterCount(n) >= 3 && !numbers && !hasOddCase(n, capitals)
        && certainty >= (weDoubt ? kSecondUnsure : kNetworkSure))
        return replaced(ours, network);
    const bool weKnowIt = dependable && allSure(ours) && letterCount(o) >= 3 && std::any_of(o.begin(), o.end(), isCyrillic);
    if (weKnowIt && !allSure(network) && certainty < kNetworkSure)
        return confirmed(ours);
    // Буквата "ъ" мрежата понякога изпуска: "дръжка" -> "држка".
    static const QRegularExpression hardSigns(QStringLiteral("[ъь]"));
    if (weKnowIt && QString(oFolded).remove(hardSigns) == QString(nFolded).remove(hardSigns))
        return confirmed(ours);

    // Мрежата сама не е сигурна, а ние сме. За една-две букви тя често е
    // права и при малка увереност ("R." и "В."), затова питаме по-рано. А щом
    // ние виждаме латиница, а тя - кирилица ("Ya." и "Чл."), питаме винаги.
    const bool otherAlphabet = std::any_of(o.begin(), o.end(), isLatin) && std::none_of(o.begin(), o.end(), isCyrillic)
                               && std::any_of(n.begin(), n.end(), isCyrillic) && std::none_of(n.begin(), n.end(), isLatin);
    if (dependable && !otherAlphabet && certainty < (letterCount(o) >= 3 || numbers ? kSecondUnsure : 45))
        return confirmed(ours);
    return std::nullopt;
}

// --- Кои думи от двата прочита са на едно и също място ------------------------

// Няколко наши думи срещу няколко думи на втория четец на едно и също място.
// Обикновено са по една, но единият може да е слепил "м и" в "ми".
struct Group
{
    QList<int> ours;   // номера на думите в двата списъка
    QList<int> second;
};

// Групите в реда, в който ги чете нашата програма, а след тях - думите,
// които вижда само вторият четец.
QList<Group> groupsOf(const QList<OcrWord> &ours, const QList<OcrWord> &second)
{
    // Всяка дума е точка, а застъпените думи са свързани с линия. Групата е
    // всичко, до което се стига по линиите (непресичащи се множества:
    // parent сочи към "представителя" на групата).
    const int n = int(ours.size()), all = n + int(second.size());
    QList<int> parent(all);
    std::iota(parent.begin(), parent.end(), 0);
    const std::function<int(int)> root = [&](int i) {
        while (parent[i] != i)
            i = parent[i] = parent[parent[i]];
        return i;
    };
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < second.size(); ++j) {
            if (OcrWords::overlap(ours[i].box, second[j].box) > 0.5)
                parent[root(n + j)] = root(i);
        }
    }
    QList<Group> groups;
    QHash<int, qsizetype> index; // представител -> номер в groups
    for (int i = 0; i < all; ++i) {
        const int r = root(i);
        auto it = index.find(r);
        if (it == index.end()) {
            it = index.insert(r, groups.size());
            groups << Group();
        }
        if (i < n)
            groups[*it].ours << i;
        else
            groups[*it].second << i - n;
    }
    return groups;
}

QList<OcrWord> pick(const QList<OcrWord> &words, const QList<int> &indexes)
{
    QList<OcrWord> picked;
    for (int i : indexes)
        picked << words[i];
    return picked;
}

// Главните букви на всеки ред от нашия прочит - по тях се познава заглавието.
struct Capitals
{
    int capital = 0;
    int all = 0;

    void add(const QString &text, int sign = 1)
    {
        for (QChar c : text) {
            all += c.isLetter() ? sign : 0;
            capital += c.isUpper() ? sign : 0;
        }
    }
};

// С главни букви ли е редът, ако не гледаме самите думи words? Когато на реда
// няма други думи, решава как са изписани те.
bool restIsCapitals(Capitals line, const QList<OcrWord> &words)
{
    const QString text = joined(words);
    line.add(text, -1);
    return line.all > 0 ? line.capital * 2 > line.all : text == text.toUpper();
}

// Дума, която вижда само вторият четец: истински текст ли е, или прашинка?
bool isRealText(const OcrWord &word)
{
    return word.confidence >= kSecondUnsure && (letterCount(word.text) >= 2 || !digitsOf(word.text).isEmpty());
}

} // namespace

// --- CheckedText -------------------------------------------------------------

int CheckedText::open() const
{
    return int(std::count_if(disputes.begin(), disputes.end(), [](const Dispute &d) { return d.answer == Dispute::Answer::Open; }));
}

bool CheckedText::tooManyDisputes() const
{
    return disputes.size() > std::max<qsizetype>(12, words.size() * 15 / 100);
}

QList<OcrWord> CheckedText::result() const
{
    // Вторият четец брои редовете по свой начин. С отрицателни номера
    // пропуснатият текст не може да се смеси с нашите редове.
    const auto missedLine = [](const OcrWord &word) { return -1 - word.line; };
    // Казаното от човек не се оспорва от програмата.
    const auto confirm = [](OcrWord &word) {
        word.confidence = 100;
        word.doubtful = false;
        word.sure = true;
    };
    QList<OcrWord> text;
    int next = 0; // следващата непрехвърлена дума
    for (const Dispute &d : disputes) {
        while (next < d.first)
            text << words[next++];
        if (d.answer == Dispute::Answer::Open)
            continue; // нашите думи ще се прехвърлят на следващата стъпка
        if (d.answer == Dispute::Answer::Ours) {
            for (; next < d.first + d.count; ++next) {
                text << words[next];
                confirm(text.last());
            }
            continue;
        }
        const int line = d.count > 0 ? words[d.first].line : 0;
        if (d.answer == Dispute::Answer::Other) {
            for (OcrWord word : d.otherWords) {
                word.line = d.count > 0 ? line : missedLine(word);
                text << word;
            }
        } else if (!d.typed.trimmed().isEmpty()) {
            OcrWord word;
            word.text = d.typed.simplified();
            confirm(word);
            word.box = d.box;
            word.line = d.count > 0 ? line : missedLine(d.otherWords.first());
            text << word;
        }
        next = d.first + d.count;
    }
    while (next < words.size())
        text << words[next++];
    return text;
}

// --- OcrCompare --------------------------------------------------------------

QString OcrCompare::inCyrillic(const QString &text)
{
    QString result = text;
    for (QChar &c : result)
        c = swapped(c, kLatinTwins, kCyrillicTwins);
    return result;
}

QString OcrCompare::inLatin(const QString &text)
{
    QString result = text;
    for (QChar &c : result)
        c = swapped(c, kCyrillicTwins, kLatinTwins);
    return result;
}

QString OcrCompare::folded(const QString &text)
{
    static const QString quotes = QStringLiteral("„“”\"«»'‘’‚`´");
    static const QString dashes = QStringLiteral("-–—−‐‑");
    static const QString punctuation = QStringLiteral(".,;:!?()[]{}/\\|_~*•·…^");
    // "18 – 22", "18— 22" и "18-22" са едно и също.
    static const QRegularExpression range(QStringLiteral("(?<=\\d)\\s*[-–—−]\\s*(?=\\d)"));
    const QString same = inCyrillic(text.simplified()).toLower().replace(range, QStringLiteral("-"));
    QString result;
    for (qsizetype i = 0; i < same.size(); ++i) {
        QChar c = same.at(i);
        if (quotes.contains(c))
            continue;
        const bool dash = dashes.contains(c);
        if (!dash && c != QLatin1Char(' ') && !punctuation.contains(c)) {
            result += c == QChar(u'º') ? QChar(u'°') : c;
            continue;
        }
        // Разделител: значи нещо само между две цифри ("1,5", "18–22",
        // "120/80", "5 10") и като минус пред число.
        const bool digitAfter = i + 1 < same.size() && same.at(i + 1).isDigit();
        const bool digitBefore = i > 0 && same.at(i - 1).isDigit();
        if (!digitAfter || !(digitBefore || (dash && (i == 0 || same.at(i - 1) == QLatin1Char(' ')))))
            continue;
        result += dash ? QLatin1Char('-') : c == QLatin1Char('.') ? QLatin1Char(',') : c;
    }
    return result;
}

CheckedText OcrCompare::alone(const QList<OcrWord> &ours)
{
    CheckedText text;
    text.words = ours;
    for (int i = 0; i < ours.size(); ++i) {
        const OcrWord &word = ours[i];
        if (!word.doubtful)
            continue;
        Dispute d;
        d.box = word.box;
        d.first = i;
        d.count = 1;
        d.ours = word.text;
        if (folded(word.other) != folded(word.text) && !word.other.isEmpty()) {
            OcrWord other = word;
            other.text = word.other;
            d.other = word.other;
            d.otherWords = {other};
        }
        text.disputes << d;
    }
    return text;
}

CheckedText OcrCompare::compare(const QList<OcrWord> &ours, const QList<OcrWord> &secondRaw, SecondReader reader)
{
    QList<OcrWord> second = secondRaw;
    for (OcrWord &word : second)
        word.text = tidied(word.text);
    QHash<int, Capitals> lines;
    for (const OcrWord &word : ours)
        lines[word.line].add(word.text);

    const QList<Group> groups = groupsOf(ours, second);
    CheckedText text;
    QHash<int, int> placeOf; // дума на втория четец -> след коя дума от text.words стои
    const auto ask = [&text](const QList<OcrWord> &ourWords, const QList<OcrWord> &secondWords) {
        Dispute d;
        d.first = int(text.words.size());
        d.count = int(ourWords.size());
        d.ours = joined(ourWords);
        d.other = joined(secondWords);
        d.otherWords = secondWords;
        d.box = boxOf(ourWords).united(boxOf(secondWords));
        text.words << ourWords;
        text.disputes << d;
    };

    // 1. Местата, на които нашата програма е прочела нещо.
    for (const Group &group : groups) {
        if (group.ours.isEmpty())
            continue;
        const QList<OcrWord> o = pick(ours, group.ours), s = pick(second, group.second);
        if (s.isEmpty()) {
            // Вторият не вижда нищо тук. Знак без букви е прашинка, несигурна
            // дума - въпрос, а сигурната остава (и ИИ пропуска думи).
            const OcrWord &word = o.first();
            if (word.doubtful || (word.confidence < 80 && letterCount(word.text) > 0))
                ask(o, {});
            else if (word.confidence >= 80 || letterCount(word.text) > 0)
                text.words << o;
            continue;
        }
        // Равен брой думи - сравняват се една по една, за да се пита само за сгрешената.
        const qsizetype pairs = o.size() == s.size() ? o.size() : 1, size = o.size() / pairs;
        for (qsizetype i = 0; i < pairs; ++i) {
            const QList<OcrWord> our = o.mid(i * size, size), other = s.mid(i * (s.size() / pairs), s.size() / pairs);
            const Settled settled = reader == SecondReader::Google
                                        ? settleWithGoogle(our, other)
                                        : settleWithNetwork(our, other, restIsCapitals(lines.value(our.first().line), our));
            if (settled)
                text.words << *settled;
            else
                ask(our, other);
        }
        for (int i : group.second)
            placeOf[i] = int(text.words.size());
    }

    // 2. Текстът, който вижда само вторият. Съседните думи са един въпрос.
    QList<QList<int>> missed;
    for (int i = 0; i < second.size(); ++i) {
        if (placeOf.contains(i) || !isRealText(second[i]))
            continue;
        const bool continues = !missed.isEmpty() && std::none_of(placeOf.keyBegin(), placeOf.keyEnd(), [&](int known) {
            return known > missed.last().last() && known < i;
        });
        const int height = second[i].box.height();
        if (continues && qAbs(second[i].box.center().y() - second[missed.last().last()].box.center().y()) < 3 * height)
            missed.last() << i;
        else
            missed << QList<int>{i};
    }
    for (const QList<int> &run : std::as_const(missed)) {
        Dispute d;
        // Мястото в текста: след думата, която вторият чете точно преди пропуснатото.
        for (int i = run.first() - 1; i >= 0 && d.first == 0; --i)
            d.first = placeOf.value(i, 0);
        d.otherWords = pick(second, run);
        d.other = joined(d.otherWords);
        d.box = boxOf(d.otherWords);
        text.disputes << d;
    }
    std::stable_sort(text.disputes.begin(), text.disputes.end(), [](const Dispute &a, const Dispute &b) {
        return a.first != b.first ? a.first < b.first : a.count < b.count; // вмъкването е преди замяната
    });
    return text;
}
