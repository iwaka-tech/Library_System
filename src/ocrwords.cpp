#include "ocrwords.h"

#include <QRegularExpression>
#include <QSet>
#include <QStringList>

#include <algorithm>
#include <cstring>

namespace {

// Под тази увереност думата се отбелязва за проверка.
constexpr double kDoubtfulBelow = 60;

// \w и \d да важат и за кирилицата, а не само за латиницата.
const auto kUnicode = QRegularExpression::UseUnicodePropertiesOption;

// Мерни единици, които в българските книги се пишат на латиница.
// Без списъка "mg" се чете от българския модел като "те".
bool isLatinUnit(const QString &text)
{
    static const QSet<QString> units = [] {
        const QString all = QStringLiteral(
            "mg ml cm mm kg g l dl µg μg mcg Hg mmHg mmol mol kcal cal kJ kPa MPa Pa Hz kHz MHz GHz m km nm µm μm "
            "IU UI U V W kW mV mA A h s min ms pH mEq bar ppm cc KB MB GB TB kB dB mAh kWh Wh rpm");
        const QStringList list = all.split(QLatin1Char(' '));
        return QSet<QString>(list.begin(), list.end());
    }();
    return units.contains(text);
}

bool isBulgarianUnit(const QString &text)
{
    static const QSet<QString> units = [] {
        const QString all = QStringLiteral("мг мл см мм кг г л дл мкг м км нм мкм ч с мин т лв бр В А Вт кВт");
        const QStringList list = all.split(QLatin1Char(' '));
        return QSet<QString>(list.begin(), list.end());
    }();
    return units.contains(text);
}

bool hasLatinLetter(const QString &text)
{
    return std::any_of(text.begin(), text.end(), [](QChar c) { return c.unicode() < 128 && c.isLetter(); });
}

bool hasCyrillicLetter(const QString &text)
{
    return std::any_of(text.begin(), text.end(), [](QChar c) { return c.script() == QChar::Script_Cyrillic; });
}

// Буква, която я няма в кирилицата. "ce" може да е сбъркано "се", но "V" не
// прилича на никоя българска буква - значи там наистина има латиница.
bool hasPurelyLatinLetter(const QString &text)
{
    static const QString twins = QStringLiteral("aeopcxykmbnurABCEHKMOPTXY");
    return std::any_of(text.begin(), text.end(),
                       [](QChar c) { return c.unicode() < 128 && c.isLetter() && !twins.contains(c); });
}

QString digitsOf(const QString &text)
{
    QString digits;
    for (QChar c : text)
        if (c.isDigit())
            digits += c;
    return digits;
}

QString joined(const QList<OcrWord> &words)
{
    QStringList texts;
    for (const OcrWord &w : words)
        texts << w.text;
    return texts.join(QLatin1Char(' '));
}

double weakest(const QList<OcrWord> &words)
{
    double result = words.isEmpty() ? 0 : 100;
    for (const OcrWord &w : words)
        result = std::min(result, w.confidence);
    return result;
}

// Дума, която не прилича на истинска: "ОбрИВ", "ДЕС“НЧ", "cтол" (с латинско c), "6оли".
bool looksBroken(const QString &text)
{
    static const QRegularExpression smallThenCapital(QStringLiteral("[а-яѝ][А-ЯЍ]"));
    static const QRegularExpression signInside(QStringLiteral("\\w[^\\w\\s\\-–—.,'’/°%@+:]\\w"), kUnicode);
    static const QRegularExpression mixed(QStringLiteral("[A-Za-z][А-Яа-яѝ]|[А-Яа-яѝ][A-Za-z]"));
    static const QRegularExpression digitInside(QStringLiteral("[а-яѝ]\\d|\\d([А-Яа-яѝ]{2,})"));
    const QString word = OcrWords::core(text);
    if (smallThenCapital.match(word).hasMatch() || signInside.match(word).hasMatch() || mixed.match(word).hasMatch())
        return true;
    const QRegularExpressionMatch m = digitInside.match(word);
    return m.hasMatch() && !isBulgarianUnit(m.captured(1)); // "20мг" е наред
}

// Число със знак за процент или градус: "70%", "37,5°C". Тези знаци ги няма в българския модел.
bool isPercentOrDegree(const QString &text)
{
    static const QRegularExpression re(QStringLiteral("^[^\\w%°]*\\d[\\d.,\\-–—]*\\s?[%‰°][CF]?[^\\w%°]*$"), kUnicode);
    return re.match(text).hasMatch();
}

// Едно място на страницата и какво е прочел там всеки от двата модела.
// Обикновено е по една дума, но единият може да е слепил две ("кгтой").
struct Place
{
    enum Choice { Undecided, Bulgarian, English };

    QList<OcrWord> bul;
    QList<OcrWord> eng;
    Choice choice = Undecided;
    bool sure = false;     // решено по речник - помага да се решат и съседните думи
    bool byRule = false;   // решено по правило за знаци и мерни единици
    bool doubtful = false;

    void choose(Choice c, bool isSure = false)
    {
        choice = c;
        sure = isSure;
    }
    void chooseByRule(Choice c)
    {
        choice = c;
        byRule = true;
    }
    // При равни други условия - прочитът с по-голяма увереност.
    void chooseMoreConfident() { choose(weakest(eng) > weakest(bul) ? English : Bulgarian); }

    const QList<OcrWord> &chosen() const { return choice == English ? eng : bul; }
};

// Събира думите от двата прочита по места: правоъгълници, които се застъпват,
// са една и съща дума от страницата.
QList<Place> placesOf(const QList<OcrWord> &bulgarian, const QList<OcrWord> &english)
{
    QList<Place> places;
    QList<bool> used(english.size(), false);
    for (const OcrWord &b : bulgarian) {
        Place place;
        place.bul << b;
        for (qsizetype i = 0; i < english.size(); ++i) {
            if (!used[i] && OcrWords::overlap(b.box, english[i].box) > 0.5) {
                used[i] = true;
                place.eng << english[i];
            }
        }
        // Английският модел е слепил две думи: втората отива при първата.
        if (place.eng.isEmpty() && !places.isEmpty()) {
            Place &previous = places.last();
            const bool sameEnglishWord = std::any_of(previous.eng.begin(), previous.eng.end(), [&b](const OcrWord &e) {
                return OcrWords::overlap(b.box, e.box) > 0.5;
            });
            if (sameEnglishWord) {
                previous.bul << b;
                continue;
            }
        }
        places << place;
    }
    return places;
}

// Числа, мерни единици и знаци - тук речникът не помага. true = решено е.
bool decideBySigns(Place &place, const QString &previousText, bool bulgarianKnown)
{
    const QString b = joined(place.bul), e = joined(place.eng);
    const QString bCore = OcrWords::core(b), eCore = OcrWords::core(e);

    // "%" и "°" ги има само в английския модел.
    if (eCore.startsWith(QLatin1Char(0xB0)) || (isPercentOrDegree(e) && weakest(place.eng) >= 50)) {
        place.chooseByRule(Place::English);
        return true;
    }
    // И двата видяха число. Ако цифрите се различават, единият е сбъркал - нека човек провери.
    if (OcrWords::isNumber(e) && OcrWords::isNumber(b)) {
        place.chooseMoreConfident();
        place.doubtful = digitsOf(e) != digitsOf(b);
        return true;
    }
    // Мерна единица след число ("5 mg", "120 mm Hg"), но "5 мг" остава на кирилица.
    const QString before = OcrWords::core(previousText);
    const bool afterNumber = (!before.isEmpty() && before.back().isDigit()) || isLatinUnit(before);
    if (afterNumber && isLatinUnit(eCore) && !isBulgarianUnit(bCore)) {
        place.chooseByRule(Place::English);
        return true;
    }
    // Същото, но слепено: "20mg".
    static const QRegularExpression numberAndUnit(QStringLiteral("^\\d+(?:[.,]\\d+)?\\s?(\\D+)$"));
    static const QRegularExpression leadingNumber(QStringLiteral("^[\\d.,\\s]+"));
    const QRegularExpressionMatch m = numberAndUnit.match(eCore);
    if (m.hasMatch() && isLatinUnit(m.captured(1))
        && !isBulgarianUnit(OcrWords::core(QString(bCore).remove(leadingNumber)))) {
        place.chooseByRule(Place::English);
        return true;
    }
    static const QRegularExpression cLanguage(QStringLiteral("^C(\\+\\+|#)"));
    if (cLanguage.match(eCore).hasMatch() || (eCore == QLatin1String("pH") && !bulgarianKnown)) {
        place.chooseByRule(Place::English);
        return true;
    }
    // Римски числа. Буквите П и Ш изглеждат на английския модел като II и III - тях не пипаме.
    static const QRegularExpression roman(QStringLiteral("^[IVXL]{2,}$"));
    static const QRegularExpression lookalike(QStringLiteral("^[ПШпш]$"));
    static const QRegularExpression vOrX(QStringLiteral("[VX]"));
    if (roman.match(eCore).hasMatch() && !lookalike.match(bCore).hasMatch()
        && (!bulgarianKnown || eCore.contains(vOrX))) {
        place.chooseByRule(Place::English);
        return true;
    }
    return false;
}

// "кгтой" -> "кг" + "той", ако английският модел е видял две думи и всяка от
// частите е истинска българска дума. Връща false, ако не може.
bool splitGluedWord(Place &place, const WordList &words)
{
    const qsizetype count = place.eng.size();
    const QString glued = joined(place.bul);
    if (place.bul.size() != 1 || count < 2 || count > 3 || glued.size() < count)
        return false;

    // Пробваме всички места за разрязване и вземаме най-близкото до
    // дължините на думите, които е видял английският модел.
    QStringList best;
    qsizetype bestDifference = count + 1;
    const auto tryParts = [&](const QStringList &parts) {
        qsizetype difference = 0;
        for (qsizetype i = 0; i < parts.size(); ++i) {
            if (!words.contains(OcrWords::core(parts[i])))
                return;
            difference += qAbs(parts[i].size() - place.eng[i].text.size());
        }
        if (difference < bestDifference) {
            bestDifference = difference;
            best = parts;
        }
    };
    for (qsizetype i = 1; i < glued.size(); ++i) {
        if (count == 2) {
            tryParts({glued.left(i), glued.mid(i)});
            continue;
        }
        for (qsizetype j = i + 1; j < glued.size(); ++j)
            tryParts({glued.left(i), glued.mid(i, j - i), glued.mid(j)});
    }
    if (best.isEmpty())
        return false;
    const OcrWord whole = place.bul.first();
    place.bul.clear();
    for (qsizetype i = 0; i < best.size(); ++i) {
        OcrWord part = whole;
        part.text = best[i];
        part.box = place.eng[i].box; // мястото на всяка част го знаем от английския прочит
        place.bul << part;
    }
    return true;
}

// "извоДди" -> "извоДи": от поредица еднакви букви, в която има и главна, и
// малка, остава една. Истинските двойни букви ("ранна") не се пипат.
QString withoutHesitation(const QString &text)
{
    QString result;
    for (qsizetype i = 0; i < text.size();) {
        qsizetype end = i + 1;
        bool mixed = false;
        while (end < text.size() && text[end].toLower() == text[i].toLower()) {
            mixed = mixed || text[end] != text[i];
            ++end;
        }
        result += text.mid(i, mixed ? 1 : end - i);
        i = end;
    }
    return result;
}

// Повечето главни букви в кирилицата са просто увеличени малки: "изводи" и
// "ИЗВОДИ". Когато в реда няма друга буква за сравнение, Tesseract се колебае
// и записва и двете: "извоДди". Такава дума няма, затова я познаваме - а щом
// се е колебал, почти винаги е заглавие с главни букви.
void settleHesitations(QList<OcrWord> &words, const WordList &dictionary)
{
    // Тези букви изглеждат различно като главни и малки - по тях се вижда кое е.
    static const QRegularExpression telling(QStringLiteral("[абеёруф]"));
    QSet<int> lines; // редовете с главни букви
    for (OcrWord &word : words) {
        const QString single = withoutHesitation(word.text);
        if (single == word.text || dictionary.contains(OcrWords::core(word.text)) || !dictionary.contains(OcrWords::core(single)))
            continue;
        word.text = single;
        word.confidence = std::max(word.confidence, 70.0); // ниска е била заради колебанието, а думата е от речника
        if (!telling.match(single).hasMatch())
            lines << word.line;
    }
    for (OcrWord &word : words) {
        if (lines.contains(word.line) && !telling.match(word.text).hasMatch())
            word.text = word.text.toUpper();
    }
}

// При размазана дума Tesseract понякога познава буквите, но бърка мястото:
// "200" излиза широко колкото една точка. Тогава думата заема празното между
// съседите си - иначе рамката при въпроса и маркираното в PDF файла са встрани.
void widenBrokenPlaces(QList<OcrWord> &words)
{
    for (qsizetype i = 0; i < words.size(); ++i) {
        OcrWord &word = words[i];
        const OcrWord *left = i > 0 && words[i - 1].line == word.line ? &words[i - 1] : nullptr;
        const OcrWord *right = i + 1 < words.size() && words[i + 1].line == word.line ? &words[i + 1] : nullptr;
        const int letters = int(OcrWords::letterCount(word.text));
        if (letters == 0 || (!left && !right))
            continue;
        const QRect around = (left ? left->box : right->box).united(right ? right->box : left->box);
        const int height = std::max(left ? left->box.height() : 0, right ? right->box.height() : 0);
        // Една буква е широка около половината от височината на реда. При
        // 8800 прочетени думи никоя истинска не беше по-тясна от 0.17.
        if (word.box.width() >= letters * height * 0.15)
            continue;
        const int usual = int(letters * height * 0.6), gap = height / 4;
        int from = left ? left->box.right() + gap : word.box.left() - usual;
        int to = right ? right->box.left() - gap : word.box.right() + usual;
        if (to - from > 2 * usual) { // напр. между две колони - само обичайната ширина
            from = std::max(from, word.box.center().x() - usual / 2);
            to = std::min(to, from + usual);
        }
        if (to - from > word.box.width())
            word.box = QRect(QPoint(from, around.top()), QPoint(to, around.bottom()));
    }
}

} // namespace

// --- WordList ----------------------------------------------------------------

WordList::WordList(const QByteArray &words)
{
    QList<QByteArray> list;
    for (const QByteArray &line : words.split('\n')) {
        const QByteArray word = QString::fromUtf8(line).trimmed().toLower().toUtf8();
        if (!word.isEmpty())
            list << word;
    }
    std::sort(list.begin(), list.end());
    list.erase(std::unique(list.begin(), list.end()), list.end());
    m_starts.reserve(list.size());
    for (const QByteArray &word : list) {
        m_starts << m_data.size();
        m_data += word + '\n';
    }
}

QByteArrayView WordList::wordAt(qsizetype start) const
{
    const char *begin = m_data.constData() + start;
    const void *end = std::memchr(begin, '\n', size_t(m_data.size() - start));
    return QByteArrayView(begin, static_cast<const char *>(end));
}

bool WordList::contains(const QString &word) const
{
    const QByteArray wanted = word.toLower().toUtf8();
    const auto found = std::lower_bound(m_starts.begin(), m_starts.end(), wanted, [this](qsizetype start, const QByteArray &w) {
        return wordAt(start) < QByteArrayView(w);
    });
    return found != m_starts.end() && wordAt(*found) == QByteArrayView(wanted);
}

// --- OcrWords ----------------------------------------------------------------

QString OcrWords::core(const QString &text)
{
    static const QString around = QStringLiteral(" .,;:!?()[]{}«»„“”\"'’‘`*|/\\–—-_=<>~•");
    qsizetype from = 0, to = text.size();
    while (from < to && around.contains(text.at(from)))
        ++from;
    while (to > from && around.contains(text.at(to - 1)))
        --to;
    return text.mid(from, to - from);
}

bool OcrWords::isKnown(const QString &text, const WordList &words)
{
    static const QRegularExpression separators(QStringLiteral("[\\s\\-–—/]+"));
    bool any = false;
    const QStringList parts = core(text).split(separators, Qt::SkipEmptyParts);
    for (const QString &part : parts) {
        const QString word = core(part);
        if (word.isEmpty() || digitsOf(word).size() == word.size())
            continue; // числата не са в речника
        if (!words.contains(word))
            return false;
        any = true;
    }
    return any;
}

qsizetype OcrWords::letterCount(const QString &text)
{
    return std::count_if(text.begin(), text.end(), [](QChar c) { return c.isLetterOrNumber(); });
}

bool OcrWords::isNumber(const QString &text)
{
    static const QRegularExpression re(QStringLiteral("^[^\\w%°]*[+\\-–—<>~±]?\\d[\\d.,:/\\-–—]*[^\\w%°]*$"), kUnicode);
    return re.match(text).hasMatch();
}

int OcrWords::usualHeight(const QList<OcrWord> &words, int ifNone)
{
    if (words.isEmpty())
        return ifNone;
    QList<int> heights;
    for (const OcrWord &word : words)
        heights << word.box.height();
    std::nth_element(heights.begin(), heights.begin() + heights.size() / 2, heights.end());
    return std::max(8, heights.at(heights.size() / 2));
}

double OcrWords::overlap(const QRect &a, const QRect &b)
{
    const QRect common = a.intersected(b);
    if (common.isEmpty())
        return 0;
    const double smaller = std::min(double(a.width()) * a.height(), double(b.width()) * b.height());
    return double(common.width()) * common.height() / smaller;
}

QList<OcrWord> OcrWords::parse(const QString &tsv)
{
    // Колони: level page_num block_num par_num line_num word_num left top width height conf text
    // Интересуват ни само редовете с level 5 - това са думите.
    QList<OcrWord> words;
    QStringList lastLine;
    int line = -1;
    const QStringList rows = tsv.split(QLatin1Char('\n'));
    for (const QString &row : rows) {
        const QStringList c = row.split(QLatin1Char('\t'));
        if (c.size() < 12 || c[0] != QLatin1String("5") || c[11].trimmed().isEmpty())
            continue;
        const QStringList thisLine = c.mid(1, 4); // страница, блок, абзац, ред
        if (thisLine != lastLine) {
            lastLine = thisLine;
            ++line;
        }
        OcrWord word;
        word.text = c[11].trimmed();
        word.confidence = c[10].toDouble();
        word.box = QRect(c[6].toInt(), c[7].toInt(), c[8].toInt(), c[9].toInt());
        word.line = line;
        words << word;
    }
    return words;
}

QList<OcrWord> OcrWords::choose(QList<OcrWord> bulgarian, const QList<OcrWord> &english,
                                const WordList &bulgarianWords, const WordList &englishWords)
{
    settleHesitations(bulgarian, bulgarianWords);
    QList<Place> places = placesOf(bulgarian, english);

    // Първи проход: местата, които се решават сами за себе си.
    for (qsizetype i = 0; i < places.size(); ++i) {
        Place &place = places[i];
        const QString b = joined(place.bul), e = joined(place.eng);
        if (e.isEmpty()) {
            place.choose(Place::Bulgarian, hasCyrillicLetter(b));
            continue;
        }
        const bool bulgarianKnown = isKnown(b, bulgarianWords), englishKnown = isKnown(e, englishWords);
        const QString previousText = i > 0 ? joined(places[i - 1].chosen()) : QString();
        if (decideBySigns(place, previousText, bulgarianKnown))
            continue;
        if (!bulgarianKnown && splitGluedWord(place, bulgarianWords)) {
            place.choose(Place::Bulgarian, true);
        } else if (bulgarianKnown && !englishKnown) {
            place.choose(Place::Bulgarian, true);
        } else if (englishKnown && !bulgarianKnown && hasLatinLetter(e) && core(e).size() >= 3 && weakest(place.eng) >= 50) {
            place.choose(Place::English, true);
        } else if (isNumber(e) || isNumber(b)) {
            // Единият вижда число, другият - дума ("57" / "a7").
            place.chooseMoreConfident();
            place.doubtful = true;
        }
    }

    // Втори проход: думи, които са истински и на двата езика ("Ha" е и в
    // английския речник) или на нито един (имена, термини). Гледаме какви са
    // най-близките сигурни думи отляво и отдясно, а накрая - увереността.
    const auto neighbour = [&places](qsizetype index, int step) {
        for (qsizetype i = index + step, seen = 0; seen < 4 && i >= 0 && i < places.size(); i += step, ++seen) {
            if (places[i].sure && qAbs(places[i].bul.first().line - places[index].bul.first().line) <= 2)
                return places[i].choice;
        }
        return Place::Undecided;
    };
    for (qsizetype i = 0; i < places.size(); ++i) {
        Place &place = places[i];
        if (place.choice != Place::Undecided)
            continue;
        const Place::Choice left = neighbour(i, -1), right = neighbour(i, 1);
        const QString b = joined(place.bul), e = joined(place.eng);
        const bool bulgarianKnown = isKnown(b, bulgarianWords), englishKnown = isKnown(e, englishWords);
        const double bConfidence = weakest(place.bul), eConfidence = weakest(place.eng);
        const bool latinForSure = hasPurelyLatinLetter(core(e));

        if (left == Place::English && right == Place::English)
            place.choose(Place::English);
        else if (bulgarianKnown && left != Place::English && right != Place::English
                 && (left == Place::Bulgarian || right == Place::Bulgarian))
            place.choose(Place::Bulgarian);
        else if (englishKnown && !bulgarianKnown && eConfidence >= bConfidence)
            place.choose(Place::English);
        else if (latinForSure && englishKnown && e.size() >= 3 && eConfidence >= 90 && eConfidence > bConfidence)
            place.choose(Place::English);
        else if (latinForSure && eConfidence >= bConfidence + (bulgarianKnown ? 15 : 5))
            place.choose(Place::English);
        else
            place.choose(Place::Bulgarian);
    }

    QList<OcrWord> result;
    static const QRegularExpression onlyDashes(QStringLiteral("^[-–—_=]{2,}$"));
    static const QRegularExpression letterOrDigit(QStringLiteral("\\w"), kUnicode);
    static const QRegularExpression loneO(QStringLiteral("^[оo][.,;:]?$"));
    for (const Place &place : places) {
        const bool english = place.choice == Place::English;
        const WordList &dictionary = english ? englishWords : bulgarianWords;
        const QString other = joined(english ? place.bul : place.eng);
        // Другият прочит също ли е истинска дума? "на" и "Ha" са думи и двете.
        const bool otherKnown = isKnown(other, english ? bulgarianWords : englishWords);
        for (OcrWord word : place.chosen()) {
            word.line = place.bul.first().line; // номерата на редовете са от българския прочит
            if (onlyDashes.match(word.text).hasMatch())
                word.text = QStringLiteral("–"); // дългото тире също го няма в моделите
            if (core(word.text) == QStringLiteral("й"))
                word.text.replace(QChar(u'й'), QChar(u'ѝ')); // сама за себе си "й" не е дума
            if (loneO.match(word.text).hasMatch() && !result.isEmpty() && result.last().line == word.line)
                word.text[0] = QLatin1Char('0'); // нито "о": в "от 0 до 14" това е нула
            if (other != word.text)
                word.other = other;
            const bool known = isKnown(word.text, dictionary);
            word.sure = place.byRule || (known && !otherKnown);
            const bool unknown = !dictionary.isEmpty() && core(word.text).size() > 2 && !known && !isNumber(word.text)
                                 && !isPercentOrDegree(word.text);
            word.doubtful = letterOrDigit.match(word.text).hasMatch()
                            && (place.doubtful || word.confidence < kDoubtfulBelow || looksBroken(word.text)
                                || (unknown && word.confidence < 85));
            result << word;
        }
    }
    widenBrokenPlaces(result);
    return result;
}
