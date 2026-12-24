#include "searchquery.h"

#include <QRegularExpression>

#include <algorithm>

namespace {

using Kind = SearchNode::Kind;

// --- 1. Текстът се нарязва на части: думи, фрази в кавички, AND/OR/NOT, скоби

struct Token
{
    enum Type { Word, Phrase, And, Or, Not, Open, Close };
    Type type;
    QString text;
};

bool isQuote(QChar c)
{
    return QStringLiteral("\"“”„«»").contains(c);
}

// Какво може да стои в дума. Всичко друго ([ ] = / : , ...) значи нещо в
// някоя от базите, затова само разделя думите.
bool isWordChar(QChar c)
{
    return c.isLetterOrNumber() || c.isMark() || QStringLiteral("-'’.+#*").contains(c);
}

QString cleanWord(QString word)
{
    // Препинателните знаци в края не са част от думата: "sheep.", "C#."
    static const QRegularExpression punctuation(QStringLiteral("^[-'’.]+|[-'’.]+$"));
    word.remove(punctuation);
    if (isSymbolWord(word))
        return word;
    // "*" накрая = "с всякакво окончание" (bruc* -> brucella, brucellosis).
    // При под 4 букви PubMed го отказва, затова там звездата отпада.
    const bool anyEnding = word.endsWith(QLatin1Char('*'));
    static const QRegularExpression symbols(QStringLiteral("[+#*]"));
    static const QRegularExpression edges(QStringLiteral("^[^\\p{L}\\p{N}]+|[^\\p{L}\\p{N}\\p{M}]+$"),
                                          QRegularExpression::UseUnicodePropertiesOption);
    word.remove(symbols).remove(edges);
    return anyEnding && word.size() >= 4 ? word + QLatin1Char('*') : word;
}

QStringList cleanWords(const QString &text)
{
    QStringList words;
    QString current;
    for (const QChar c : text + QLatin1Char(' ')) {
        if (isWordChar(c)) {
            current += c;
        } else if (!current.isEmpty()) {
            if (const QString w = cleanWord(current); !w.isEmpty())
                words << w;
            current.clear();
        }
    }
    return words;
}

std::vector<Token> tokenize(const QString &text)
{
    std::vector<Token> tokens;
    for (qsizetype i = 0; i < text.size();) {
        const QChar c = text.at(i);
        qsizetype end = i + 1;
        if (isQuote(c)) {
            while (end < text.size() && !isQuote(text.at(end)))
                ++end;
            if (end == text.size()) { // незатворена кавичка - пренебрегваме я
                ++i;
                continue;
            }
            if (const QStringList words = cleanWords(text.mid(i + 1, end - i - 1)); !words.isEmpty())
                tokens.push_back({Token::Phrase, words.join(QLatin1Char(' '))});
            i = end + 1;
            continue;
        }
        if (c == QLatin1Char('(') || c == QLatin1Char(')')) {
            tokens.push_back({c == QLatin1Char('(') ? Token::Open : Token::Close, {}});
        } else if (isWordChar(c)) {
            while (end < text.size() && isWordChar(text.at(end)))
                ++end;
            const QString raw = text.mid(i, end - i);
            // Операторите са само с ГЛАВНИ букви (както в PubMed и Google).
            // Малките "and", "or", "not" са обикновени думи без значение за
            // темата, но Scopus и Web of Science биха ги взели за оператори.
            if (raw == QLatin1String("AND"))
                tokens.push_back({Token::And, {}});
            else if (raw == QLatin1String("OR"))
                tokens.push_back({Token::Or, {}});
            else if (raw == QLatin1String("NOT"))
                tokens.push_back({Token::Not, {}});
            else if (!QStringList{QStringLiteral("and"), QStringLiteral("or"), QStringLiteral("not")}.contains(raw.toLower()))
                if (const QString w = cleanWord(raw); !w.isEmpty())
                    tokens.push_back({Token::Word, w});
        }
        i = end;
    }
    return tokens;
}

// --- 2. От частите се строи дърво (рекурсивно спускане)
//
//   или  = и { OR и }
//   и    = част { [AND] част } { NOT част }
//   част = дума | "фраза" | ( или )
//
// Парсерът прощава: излишни скоби и висящи оператори се прескачат - студентът
// търси, а не пише програма.
class Parser
{
public:
    explicit Parser(std::vector<Token> tokens)
        : m_tokens(std::move(tokens))
    {
    }

    std::optional<SearchNode> parse()
    {
        std::vector<SearchNode> parts;
        while (m_pos < m_tokens.size()) {
            if (auto node = parseOr())
                parts.push_back(std::move(*node));
            if (at(Token::Close)) // затваряща скоба без отваряща
                ++m_pos;
        }
        return combine(Kind::And, std::move(parts));
    }

private:
    bool at(Token::Type type) const { return m_pos < m_tokens.size() && m_tokens[m_pos].type == type; }

    static std::optional<SearchNode> combine(Kind kind, std::vector<SearchNode> parts)
    {
        if (parts.empty())
            return std::nullopt;
        if (parts.size() == 1)
            return std::move(parts.front());
        return SearchNode{kind, {}, std::move(parts)};
    }

    std::optional<SearchNode> parseOr()
    {
        std::vector<SearchNode> options;
        while (true) {
            if (auto node = parseAnd())
                options.push_back(std::move(*node));
            if (!at(Token::Or))
                break;
            ++m_pos;
        }
        return combine(Kind::Or, std::move(options));
    }

    std::optional<SearchNode> parseAnd()
    {
        std::vector<SearchNode> required, excluded;
        bool negate = false;
        while (m_pos < m_tokens.size() && !at(Token::Or) && !at(Token::Close)) {
            const Token &token = m_tokens[m_pos++];
            if (token.type == Token::And)
                continue;
            if (token.type == Token::Not) {
                negate = true;
                continue;
            }
            std::optional<SearchNode> node;
            if (token.type == Token::Open) {
                node = parseOr();
                if (at(Token::Close))
                    ++m_pos;
            } else {
                node = SearchNode{token.type == Token::Word ? Kind::Word : Kind::Phrase, token.text, {}};
            }
            if (node)
                (negate ? excluded : required).push_back(std::move(*node));
            negate = false;
        }
        auto all = combine(Kind::And, std::move(required));
        // Само "NOT x" значи "всичко друго на света" - няма какво да се търси.
        if (!all || excluded.empty())
            return all;
        excluded.insert(excluded.begin(), std::move(*all));
        return SearchNode{Kind::Not, {}, std::move(excluded)};
    }

    std::vector<Token> m_tokens;
    size_t m_pos = 0;
};

} // namespace

QString writeSearch(const SearchNode &node, const SearchSyntax &syntax)
{
    if (node.kind == Kind::Word)
        return syntax.word(node.text);
    if (node.kind == Kind::Phrase)
        return syntax.phrase(node.text);
    QStringList parts;
    bool onlyWords = true;
    for (const SearchNode &child : node.children) {
        const QString text = writeSearch(child, syntax);
        const bool simple = child.children.empty();
        parts << (simple ? text : QLatin1Char('(') + text + QLatin1Char(')'));
        onlyWords = onlyWords && simple;
    }
    if (node.kind == Kind::Or)
        return parts.join(syntax.orOperator);
    if (node.kind == Kind::Not)
        return parts.join(syntax.notOperator);
    return parts.join(onlyWords ? syntax.words : syntax.andOperator);
}

bool isSymbolWord(const QString &word)
{
    // Една буква + знаци: C++, C++17, C#, F#. "Na+" и "Ca2+" са йони - там
    // знакът не е важен за търсенето.
    static const QRegularExpression pattern(QStringLiteral("^\\p{L}(\\+\\+|#)\\d{0,2}$"),
                                            QRegularExpression::UseUnicodePropertiesOption);
    return pattern.match(word).hasMatch();
}

QString findSymbolWord(const SearchNode &node)
{
    for (const QString &word : node.text.split(QLatin1Char(' '), Qt::SkipEmptyParts))
        if (isSymbolWord(word))
            return word;
    for (const SearchNode &child : node.children)
        if (const QString found = findSymbolWord(child); !found.isEmpty())
            return found;
    return {};
}

bool SearchQuery::setText(const QString &text)
{
    // "10.1002/...", "doi:10.1002/..." или цялата връзка https://doi.org/...
    static const QRegularExpression doiPattern(
        QStringLiteral("^(?:https?://(?:dx\\.)?doi\\.org/|doi:?\\s*)?(10\\.\\d{4,9}/[^\\s\"]+?)[.,;]?$"),
        QRegularExpression::CaseInsensitiveOption);
    const auto match = doiPattern.match(text.trimmed());
    doi = match.hasMatch() ? match.captured(1) : QString();
    words = doi.isEmpty() ? Parser(tokenize(text)).parse() : std::nullopt;
    return !doi.isEmpty() || words.has_value();
}

QString SearchQuery::signature() const
{
    // Редът, в който са избрани филтрите, не променя търсенето.
    QStringList sortedTypes = types, sortedLanguages = languages, sortedFields;
    for (int f : fields)
        sortedFields << QString::number(f);
    sortedTypes.sort();
    sortedLanguages.sort();
    sortedFields.sort();
    return QStringList{doi.toLower(),
                       words ? writeSearch(*words).toLower() : QString(),
                       QString::number(page),
                       sort,
                       sortedTypes.join(QLatin1Char(',')),
                       sortedLanguages.join(QLatin1Char(',')),
                       sortedFields.join(QLatin1Char(',')),
                       QStringLiteral("%1-%2").arg(yearFrom).arg(yearTo),
                       openAccessOnly ? QStringLiteral("oa") : QString(),
                       universityOnly ? QStringLiteral("uni") : QString()}
        .join(QLatin1Char('\n'));
}

const QStringList &publicationTypes()
{
    static const QStringList types{
        QStringLiteral("article"),      QStringLiteral("review"),       QStringLiteral("book"),
        QStringLiteral("book-chapter"), QStringLiteral("dissertation"), QStringLiteral("conference-paper"),
        QStringLiteral("preprint"),     QStringLiteral("report"),       QStringLiteral("dataset"),
    };
    return types;
}
