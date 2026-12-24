#pragma once

// Какво търси студентът: текстът (разбран веднъж, за всички бази) и филтрите.
//
// Защо не пращаме написаното просто така: всяка база има свой език. В Scopus
// OR се смята ПРЕДИ AND, в Web of Science - обратното; "без" е AND NOT в
// Scopus, но NOT в PubMed; забравена скоба някъде е направо грешка. Затова
// текстът става дърво (както компилаторът разбира израз), а всяка база си го
// изписва по своите правила и с всички скоби.

#include <QList>
#include <QString>
#include <QStringList>

#include <functional>
#include <optional>
#include <vector>

struct SearchNode
{
    enum class Kind { Word, Phrase, And, Or, Not };
    Kind kind = Kind::Word;
    QString text;                     // при Word и Phrase
    std::vector<SearchNode> children; // при And, Or и Not; Not = първото БЕЗ останалите
};

// Как една база изписва дървото. Стойностите тук важат за повечето бази.
struct SearchSyntax
{
    std::function<QString(const QString &)> word = [](const QString &w) { return w; };
    std::function<QString(const QString &)> phrase = [](const QString &p) {
        return QLatin1Char('"') + p + QLatin1Char('"');
    };
    QString words = QStringLiteral(" "); // между отделни думи: базите сами подразбират "и"
    QString andOperator = QStringLiteral(" AND ");
    QString orOperator = QStringLiteral(" OR ");
    QString notOperator = QStringLiteral(" NOT ");
};

QString writeSearch(const SearchNode &node, const SearchSyntax &syntax = {});

// "c++", "c#" - тук знаците СА смисълът. Някои бази ги пренебрегват и биха
// търсили само "c": милиони случайни резултати.
bool isSymbolWord(const QString &word);
QString findSymbolWord(const SearchNode &node); // първата такава дума; празно = няма

// Филтрите са подбрани като в системите за откриване на библиотеките
// (EBSCO Discovery, Primo): вид, година, език, научна област, достъп,
// плюс "само от нашия университет".
struct SearchQuery
{
    QString doi;                     // написан е DOI - търсим точно тази публикация
    std::optional<SearchNode> words; // иначе - думите
    int page = 1;
    bool openAccessOnly = false;
    QString sort;          // "" (най-подходящи), "newest", "cited"
    QStringList types;     // article, book, dissertation... (вж. publicationTypes)
    int yearFrom = 0;      // 0 = без ограничение
    int yearTo = 0;
    QStringList languages; // ISO кодове: en, bg, ru...
    QList<int> fields;     // научни области на OpenAlex (11..36)
    bool universityOnly = false;

    // false = в текста няма нито една дума за търсене.
    bool setText(const QString &text);
    // Еднакво търсене = еднакъв подпис (ключ за временната памет).
    QString signature() const;

    static constexpr int PageSize = 20;
    static constexpr int MaxPage = 50;
};

// Видовете публикации, които предлагаме за филтър.
const QStringList &publicationTypes();
