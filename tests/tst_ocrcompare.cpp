// Тестове за сравнението на двата прочита: кое се приема без въпрос, за кое
// се пита и как отговорите влизат в текста.

#include "ocrcompare.h"

#include <QtTest>

using Answer = Dispute::Answer;

class TestOcrCompare : public QObject
{
    Q_OBJECT

private slots:
    void folded_data();
    void folded();
    void decidesWithGoogle_data();
    void decidesWithGoogle();
    void decidesWithNetwork_data();
    void decidesWithNetwork();
    void capitalsFollowTheRestOfTheLine();
    void networkKnowsWhereTheSpacesAre();
    void asksOnlyForTheWrongWord();
    void gluedWordsAreSplit_data() { eachReader(); }
    void gluedWordsAreSplit();
    void missedTextIsOneQuestion();
    void dirtIsRemovedButSureWordsStay_data() { eachReader(); }
    void dirtIsRemovedButSureWordsStay();
    void answersChangeTheText();
    void withoutSecondReadingAsksOnlyForDoubtfulWords();
    void manyDisputesMeanABadPhoto();

private:
    static void eachReader(); // едно и също трябва да важи и за двамата
};

namespace {

// Дума на място номер place в ред line. "Местата" не се застъпват.
OcrWord word(const QString &text, int place, double confidence = 95, int line = 0)
{
    OcrWord w;
    w.text = text;
    w.confidence = confidence;
    w.box = QRect(place * 100, line * 50, 80, 30);
    w.line = line;
    return w;
}

QStringList textsOf(const QList<OcrWord> &words)
{
    QStringList texts;
    for (const OcrWord &w : words)
        texts << w.text;
    return texts;
}

} // namespace

void TestOcrCompare::folded_data()
{
    QTest::addColumn<QString>("a");
    QTest::addColumn<QString>("b");
    QTest::addColumn<bool>("same");
    const auto row = [](const char *name, const char *a, const char *b, bool same) {
        QTest::newRow(name) << QString::fromUtf8(a) << QString::fromUtf8(b) << same;
    };
    row("еднакви на вид букви", "се", "ce", true);
    row("главни и малки", "ПЪРВОТО", "Първото", true);
    row("кавички и точки", "„сърце“,", "\"сърце\"", true);
    row("тире в дума", "по-добре", "по добре", true);
    row("различни думи", "сърце", "сърпе", false);
    // При числата знаците вътре променят смисъла.
    row("десетична запетая", "1,5", "15", false);
    row("запетая или точка", "36,9", "36.9", true);
    row("интервал в число", "5 10", "510", false);
    row("диапазон", "18 – 22", "18-22", true);
    row("диапазон без тире", "18–22", "1822", false);
    row("минус", "-5", "5", false);
    row("налягане", "120/80", "12080", false);
    row("процент", "70%", "70", false);
    row("по-малко от", "<5", "5", false);
    row("точка накрая", "2019.", "2019", true);
}

void TestOcrCompare::folded()
{
    QFETCH(QString, a);
    QFETCH(QString, b);
    QFETCH(bool, same);
    QCOMPARE(OcrCompare::folded(a) == OcrCompare::folded(b), same);
}

void TestOcrCompare::decidesWithGoogle_data()
{
    QTest::addColumn<QString>("ours");
    QTest::addColumn<QString>("second"); // вторият прочит на Tesseract
    QTest::addColumn<bool>("sure");      // нашата дума е от речника
    QTest::addColumn<QString>("google");
    QTest::addColumn<double>("googleConfidence");
    QTest::addColumn<QString>("expected"); // какво остава без отговор на човек
    QTest::addColumn<bool>("asks");
    const auto row = [](const char *name, const char *ours, const char *second, bool sure, const char *google,
                        double confidence, const char *expected, bool asks) {
        QTest::newRow(name) << QString::fromUtf8(ours) << QString::fromUtf8(second) << sure << QString::fromUtf8(google)
                            << confidence << QString::fromUtf8(expected) << asks;
    };
    row("съгласни", "сърце", "", true, "сърце", 95, "сърце", false);
    row("различни думи", "сърце", "cbpye", true, "сърпе", 95, "сърце", true);
    row("различни цифри", "15", "", false, "1,5", 99, "15", true);
    row("различни цифри, дори 2 срещу 1", "15", "1.5", false, "1,5", 99, "15", true);
    // Различава се само азбуката.
    row("се остава на кирилица", "се", "ce", false, "ce", 95, "се", false);
    row("съкращението е от Google", "(КВ)", "(KB)", false, "(KB)", 95, "(KB)", false);
    row("римското число е по правило", "XX", "ХХ", true, "ХХ", 95, "XX", false);
    row("една буква", "А", "A", false, "A", 95, "А", false);
    // Едни и същи букви, друго изписване.
    row("цялата дума с главни", "ПЪРВОТО", "", true, "Първото", 95, "Първото", false);
    row("само първата буква", "Кант", "", true, "кант", 95, "Кант", false);
    row("кавичките са от Google", "'сърце'", "", true, "„сърце“", 95, "„сърце“", false);
    // Две от трите програми са съгласни.
    row("две срещу една", "НМ", "HIV", false, "HIV", 95, "HIV", false);
    row("но думата е от речника", "ум", "yM1", true, "yM1", 95, "ум", true);
    // Увереността.
    row("Google не е сигурен", "сърце", "", true, "сърпе", 40, "сърце", false);
    // Знаци, които Tesseract не познава.
    row("номер", "Ne", "No", false, "№", 95, "№", false);
    row("точка от списък", "е", "e", false, "•", 95, "•", false);
    row("сбъркана азбука при Google", "сърце", "", true, "cърце", 95, "сърце", false);
}

void TestOcrCompare::decidesWithGoogle()
{
    QFETCH(QString, ours);
    QFETCH(QString, second);
    QFETCH(bool, sure);
    QFETCH(QString, google);
    QFETCH(double, googleConfidence);
    QFETCH(QString, expected);
    QFETCH(bool, asks);

    OcrWord mine = word(ours, 0);
    mine.other = second;
    mine.sure = sure;
    const CheckedText text = OcrCompare::compare({mine}, {word(google, 0, googleConfidence)}, SecondReader::Google);
    QCOMPARE(textsOf(text.result()), QStringList{expected});
    QCOMPARE(text.open(), asks ? 1 : 0);
    if (asks) {
        QCOMPARE(text.disputes.first().ours, ours);
        QCOMPARE(text.disputes.first().other, google);
    }
}

void TestOcrCompare::eachReader()
{
    QTest::addColumn<SecondReader>("reader");
    QTest::newRow("мрежата") << SecondReader::Network;
    QTest::newRow("Google") << SecondReader::Google;
}

void TestOcrCompare::decidesWithNetwork_data()
{
    QTest::addColumn<OcrWord>("ours");
    QTest::addColumn<OcrWord>("network");
    QTest::addColumn<QString>("expected"); // какво остава без отговор на човек
    QTest::addColumn<bool>("asks");
    // Знакът ! след увереността: думата я има в речника.
    const auto parsed = [](const char *text, const char *confidence) {
        const QString number = QString::fromLatin1(confidence);
        OcrWord w = word(QString::fromUtf8(text), 0, number.chopped(number.endsWith('!') ? 1 : 0).toDouble());
        w.sure = number.endsWith('!');
        return w;
    };
    const auto row = [&](const char *name, const char *ours, const char *confidence, const char *network,
                         const char *networkConfidence, const char *expected, bool asks, const char *secondModel = "") {
        OcrWord mine = parsed(ours, confidence);
        mine.other = QString::fromUtf8(secondModel);
        mine.doubtful = mine.confidence < 60;
        QTest::newRow(name) << mine << parsed(network, networkConfidence) << QString::fromUtf8(expected) << asks;
    };
    // Еднакви букви: изписването е нашето, защото мрежата бърка точно него.
    row("съгласни", "сърце", "95!", "сърце", "99!", "сърце", false);
    row("главните букви са наши", "Кант", "95!", "КАНТ", "97!", "Кант", false);
    row("азбуката е наша", "(ЕС)", "92", "(EC)", "98", "(ЕС)", false);
    row("ь вместо ъ", "ъгъл", "95!", "ьгьл", "95", "ъгъл", false);
    row("курсивът обърква буквите", "cm", "95!", "ст", "80", "cm", false);
    row("излишен знак, ако се съмняваме", "-единица", "66!", "единица", "94!", "единица", false);
    row("сигурният ни знак остава", "45°.", "91", "45.", "98", "45°.", false);
    row("точка вместо запетая", "60%,", "88", "60%.", "98", "60%.", false);
    row("нулата прилича на буква", "0,9", "70", "о,9", "86", "0,9", false);
    row("самотна нула", "0", "70", "о", "90", "0", false);
    // Числата решава човек.
    row("различни цифри", "15", "95", "1,5", "99", "15", true);
    row("число вместо буквите", "иг", "62", "112", "100", "иг", true);
    row("цифра, която се появява", "ч.", "96", "4.", "95", "ч.", true, "4.");
    row("единицата остава", "ml", "80!", "т", "82", "ml", false);
    // Вторият свидетел е речникът.
    row("има я само тяхната дума", "досисто", "75", "досието", "95!", "досието", false);
    row("но мрежата не е съвсем сигурна", "досисто", "75", "досието", "80!", "досисто", true);
    row("ако и ние се съмняваме, стига", "досисто", "50", "досието", "80!", "досието", false);
    row("има я само нашата дума", "стоката", "95!", "стокага", "80", "стоката", false);
    row("истински са и двете", "година", "95!", "родина", "97!", "година", true);
    row("една буква нищо не доказва", "с", "80", "е", "99!", "с", true);
    row("изпусната буква ъ", "дръжка", "92!", "држка", "95", "дръжка", false);
    // Вторият свидетел е другият модел на Tesseract.
    row("две срещу една", "НМ", "80", "HIV", "85", "HIV", false, "HIV");
    // Колко е сигурна мрежата.
    row("не е сигурна", "сърцето", "95!", "сърцата", "40!", "сърцето", false);
    row("не е сигурна, но азбуката е друга", "Ya.", "86!", "Чл.", "30!", "Ya.", true);
    // Знаци, които Tesseract не познава или винаги бърка.
    row("номер", "Ne", "80", "№", "95", "№", false);
    row("киселинност", "РН", "85", "рН", "88", "pH", false);
}

void TestOcrCompare::decidesWithNetwork()
{
    QFETCH(OcrWord, ours);
    QFETCH(OcrWord, network);
    QFETCH(QString, expected);
    QFETCH(bool, asks);
    // Ред с още една дума, която двамата четат еднакво.
    const CheckedText text = OcrCompare::compare({word("дума", 1), ours}, {word("дума", 1), network}, SecondReader::Network);
    QCOMPARE(textsOf(text.result()), QStringList({"дума", expected}));
    QCOMPARE(text.open(), asks ? 1 : 0);
}

// Tesseract понякога разбърква главните букви. Кои са верните, се вижда от
// останалото на реда: в заглавие - всички, другаде - само първата.
void TestOcrCompare::capitalsFollowTheRestOfTheLine()
{
    const auto readWith = [](const QString &rest, const QString &ours, const QString &network) {
        return textsOf(OcrCompare::compare({word(rest, 0), word(ours, 1, 70)}, {word(rest, 0), word(network, 1)}, SecondReader::Network).result()).last();
    };
    QCOMPARE(readWith("кожен", "ОбрИВ", "обрив"), QStringLiteral("обрив"));
    QCOMPARE(readWith("ВАЖНИ", "ИЗвОДИ", "ИЗВОДИ"), QStringLiteral("ИЗВОДИ"));
    QCOMPARE(readWith("кожен", "ОбрИВ", "ОБРИВ"), QStringLiteral("ОбрИВ")); // и мрежата греши - не печелим нищо
}

// Мрежата почти никога не бърка интервалите, а Tesseract понякога.
void TestOcrCompare::networkKnowsWhereTheSpacesAre()
{
    OcrWord wide = word("по-добре", 0), first = word("ст", 0, 87), second = word("арите", 1, 92);
    wide.box = QRect(0, 0, 180, 30);
    first.box = QRect(0, 0, 40, 30);
    second.box = QRect(45, 0, 135, 30);
    OcrWord whole = word("старите", 0);
    whole.box = QRect(0, 0, 180, 30);
    whole.sure = true;
    CheckedText text = OcrCompare::compare({first, second}, {whole}, SecondReader::Network);
    QCOMPARE(textsOf(text.result()), QStringList({"старите"}));
    QCOMPARE(text.open(), 0);
    text = OcrCompare::compare({wide}, {word("по-", 0), word("добре", 1)}, SecondReader::Network);
    QCOMPARE(textsOf(text.result()), QStringList({"по-добре"})); // при тирето няма интервал
    // Тирето в началото на пряка реч остава отделно.
    second.text = QStringLiteral("Тогава");
    first.text = QStringLiteral("-");
    whole.text = QStringLiteral("-Тогава");
    text = OcrCompare::compare({first, second}, {whole}, SecondReader::Network);
    QCOMPARE(textsOf(text.result()), QStringList({"-", "Тогава"}));
}

// Две думи, чиито места малко се застъпват: пита се за сгрешената, не за двете.
void TestOcrCompare::asksOnlyForTheWrongWord()
{
    const auto at = [](OcrWord w, int left, int right) {
        w.box = QRect(QPoint(left, 0), QPoint(right, 29));
        return w;
    };
    const QList<OcrWord> ours = {at(word("година", 0), 0, 99), at(word("след", 1), 100, 180)};
    const QList<OcrWord> network = {at(word("родина", 0), 0, 150), at(word("след", 1), 151, 180)};
    const CheckedText text = OcrCompare::compare(ours, network, SecondReader::Network);
    QCOMPARE(text.disputes.size(), 1);
    QCOMPARE(text.disputes[0].ours, QStringLiteral("година"));
    QCOMPARE(text.disputes[0].other, QStringLiteral("родина"));
}

void TestOcrCompare::gluedWordsAreSplit()
{
    QFETCH(SecondReader, reader);
    OcrWord glued = word("ми", 0);
    glued.box = QRect(0, 0, 180, 30);
    const CheckedText text = OcrCompare::compare({glued, word("текст", 2)}, {word("м", 0), word("и", 1), word("текст", 2)}, reader);
    QCOMPARE(text.open(), 0);
    QCOMPARE(textsOf(text.result()), QStringList({"м", "и", "текст"}));
}

void TestOcrCompare::missedTextIsOneQuestion()
{
    // Google вижда "пропуснат текст тук" между две думи, които са ясни на всички.
    const QList<OcrWord> ours = {word("преди", 0), word("след", 4)};
    const QList<OcrWord> google = {word("преди", 0), word("пропуснат", 1), word("текст", 2), word(".", 3), word("след", 4)};
    CheckedText text = OcrCompare::compare(ours, google, SecondReader::Google);
    QCOMPARE(text.disputes.size(), 1);
    QCOMPARE(text.disputes[0].count, 0);
    QCOMPARE(text.disputes[0].other, QStringLiteral("пропуснат текст")); // самотната точка е прашинка
    QCOMPARE(textsOf(text.result()), QStringList({"преди", "след"}));
    text.disputes[0].answer = Answer::Other;
    QCOMPARE(textsOf(text.result()), QStringList({"преди", "пропуснат", "текст", "след"})); // на точното място
}

void TestOcrCompare::dirtIsRemovedButSureWordsStay()
{
    QFETCH(SecondReader, reader);
    OcrWord smudge = word("|", 1, 40), blurred = word("гьз", 2, 55), clear = word("дума", 3, 95);
    blurred.doubtful = true;
    CheckedText text = OcrCompare::compare({word("ясно", 0), smudge, blurred, clear}, {word("ясно", 0)}, reader);
    QCOMPARE(textsOf(text.result()), QStringList({"ясно", "гьз", "дума"})); // чертата е махната
    QCOMPARE(text.open(), 1); // за несигурната дума се пита
    QVERIFY(text.disputes[0].other.isEmpty());
    text.disputes[0].answer = Answer::Other; // "вторият е прав, там няма текст"
    QCOMPARE(textsOf(text.result()), QStringList({"ясно", "дума"}));
}

void TestOcrCompare::answersChangeTheText()
{
    CheckedText text = OcrCompare::compare({word("едно", 0), word("две", 1), word("три", 2)},
                                           {word("едко", 0), word("лве", 1), word("тръ", 2)}, SecondReader::Google);
    QCOMPARE(text.open(), 3);
    QCOMPARE(textsOf(text.result()), QStringList({"едно", "две", "три"})); // без отговор нищо не се сменя
    text.disputes[0].answer = Answer::Ours;
    text.disputes[1].answer = Answer::Other;
    text.disputes[2].answer = Answer::Typed;
    text.disputes[2].typed = QStringLiteral(" три  пъти ");
    QCOMPARE(text.open(), 0);
    QCOMPARE(textsOf(text.result()), QStringList({"едно", "лве", "три пъти"}));
    QCOMPARE(text.result().last().box, word("три", 2).box);
    text.disputes[2].typed.clear(); // изтрит текст = там няма нищо
    QCOMPARE(textsOf(text.result()), QStringList({"едно", "лве"}));
}

void TestOcrCompare::withoutSecondReadingAsksOnlyForDoubtfulWords()
{
    OcrWord doubtful = word("ОбрИВ", 1, 50);
    doubtful.doubtful = true;
    doubtful.other = QStringLiteral("O6pMB");
    CheckedText text = OcrCompare::alone({word("ясно", 0), doubtful});
    QCOMPARE(text.disputes.size(), 1);
    QCOMPARE(text.disputes[0].ours, QStringLiteral("ОбрИВ"));
    QCOMPARE(text.disputes[0].other, QStringLiteral("O6pMB"));
    text.disputes[0].answer = Answer::Typed;
    text.disputes[0].typed = QStringLiteral("обрив");
    QCOMPARE(textsOf(text.result()), QStringList({"ясно", "обрив"}));
}

void TestOcrCompare::manyDisputesMeanABadPhoto()
{
    QList<OcrWord> ours, google;
    for (int i = 0; i < 40; ++i) {
        ours << word(QStringLiteral("дума"), i);
        google << word(i < 12 ? QStringLiteral("друго") : QStringLiteral("дума"), i);
    }
    QVERIFY(!OcrCompare::compare(ours, google, SecondReader::Google).tooManyDisputes());
    google[20].text = QStringLiteral("друго");
    QVERIFY(OcrCompare::compare(ours, google, SecondReader::Google).tooManyDisputes());
}

QTEST_GUILESS_MAIN(TestOcrCompare)
#include "tst_ocrcompare.moc"
