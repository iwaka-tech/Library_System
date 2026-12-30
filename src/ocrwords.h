#pragma once

// Думите от една снимана страница и изборът между двата прочита на Tesseract.
//
// Tesseract има отделен модел за всеки език. Поискаме ли "bul+eng", той сам
// избира модел за всяка дума, но често бърка: "се" става "ce", а "на" - "Ha".
// На екрана изглежда същото, но буквите са латински и търсенето не ги намира.
// От друга страна, в българския модел изобщо няма знаци като % и ° - "70%"
// излиза "7096". Затова четем страницата два пъти (веднъж "bul", веднъж "eng")
// и избираме сами, дума по дума. Вж. docs/ocr.md за измерванията.

#include <QByteArray>
#include <QList>
#include <QRect>
#include <QString>

// Една разпозната дума и мястото ѝ на снимката.
struct OcrWord
{
    QString text;
    double confidence = 0;  // 0-100: колко е сигурна програмата, която я е прочела
    QRect box;              // в пиксели от горния ляв ъгъл на снимката
    int line = 0;           // думите от един ред имат еднакъв номер
    QString other;          // вторият прочит на същото място, ако е различен
    bool doubtful = false;  // вероятно е сгрешена - иска проверка
    bool sure = false;      // потвърдена е от речника или от правило (напр. "mg" след число)
    bool skipped = false;   // първото четене е подминало мястото (вж. skippedtext.h); без текст = и второто не го е прочело
    bool covered = false;   // част от мястото ѝ е закрита (вж. hiddentext.h) - може да липсват букви
};

// Речник: подредени думи с малки букви. Търсенето е двоично - за 340 000 думи
// стигат около 18 сравнения.
class WordList
{
public:
    WordList() = default;
    // По една дума на ред, UTF-8. Няма значение как са подредени.
    explicit WordList(const QByteArray &words);

    bool isEmpty() const { return m_starts.isEmpty(); }
    qsizetype size() const { return m_starts.size(); }
    bool contains(const QString &word) const; // главни и малки букви са едно и също

    // Подреденият списък - за да се запише и следващия път да се зареди наготово.
    const QByteArray &data() const { return m_data; }

private:
    QByteArrayView wordAt(qsizetype start) const;

    QByteArray m_data;       // "а\nабат\nабитуриент\n…"
    QList<qsizetype> m_starts; // къде в m_data започва всяка дума
};

namespace OcrWords {

// Чете TSV изхода на Tesseract - таблица с всяка дума, мястото и увереността.
QList<OcrWord> parse(const QString &tsv);

// Избира за всяко място на страницата по-верния от двата прочита.
// Без речници (празни списъци) работи по останалите правила, но по-слабо.
QList<OcrWord> choose(QList<OcrWord> bulgarian, const QList<OcrWord> &english,
                      const WordList &bulgarianWords = {}, const WordList &englishWords = {});

// Думата без препинателните знаци около нея: "(сърце)," -> "сърце".
QString core(const QString &text);

// Всички думи в текста ли са в речника? "по-добре" се проверява на части.
bool isKnown(const QString &text, const WordList &words);

// Колко букви и цифри има в текста.
qsizetype letterCount(const QString &text);

// Число, евентуално със знаци около него: "36,9", "18–22", "(1985".
bool isNumber(const QString &text);

// Обичайната височина на думите. ifNone - ако няма нито една.
int usualHeight(const QList<OcrWord> &words, int ifNone);

// Каква част от по-малкия правоъгълник е покрита от другия (0-1).
// Над 0.5 = двата правоъгълника са едно и също място на страницата.
double overlap(const QRect &a, const QRect &b);

} // namespace OcrWords
