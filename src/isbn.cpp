#include "isbn.h"

namespace {

// ISBN-10 и ISSN използват един и същ алгоритъм "модул 11":
// всяка цифра се умножава по тегло, което намалява от дължината до 1:
//   ISBN-10: тегла 10, 9, 8, ... 2, 1
//   ISSN:    тегла  8, 7, 6, ... 2, 1
// Номерът е валиден, ако сумата се дели на 11 без остатък.
// Контролната (последна) цифра може да е "X", което означава 10.
//
// Пример ISBN-10 0306406152:
//   0*10 + 3*9 + 0*8 + 6*7 + 4*6 + 0*5 + 6*4 + 1*3 + 5*2 + 2*1 = 132 = 11*12
bool isValidMod11(const QString &code)
{
    const int length = code.size();
    int sum = 0;
    for (int i = 0; i < length; ++i) {
        const QChar ch = code.at(i);
        int value;
        if (ch.isDigit())
            value = ch.digitValue();
        else if (ch == QLatin1Char('X') && i == length - 1) // X само накрая
            value = 10;
        else
            return false;
        sum += value * (length - i);
    }
    return sum % 11 == 0;
}

// ISBN-13 и баркодовете EAN-13 използват "модул 10":
// цифрите се умножават последователно по 1, 3, 1, 3, ...
// Номерът е валиден, ако сумата (с контролната цифра) се дели на 10.
//
// Пример 9780306406157:
//   9*1 + 7*3 + 8*1 + 0*3 + 3*1 + 0*3 + 6*1 + 4*3 + 0*1 + 6*3 + 1*1 + 5*3 + 7*1 = 100
bool isValidEan13(const QString &code)
{
    int sum = 0;
    for (int i = 0; i < code.size(); ++i) {
        const QChar ch = code.at(i);
        if (!ch.isDigit())
            return false;
        sum += ch.digitValue() * (i % 2 == 0 ? 1 : 3);
    }
    return sum % 10 == 0;
}

} // namespace

namespace Isbn {

QString normalize(const QString &text)
{
    QString result;
    for (const QChar ch : text) {
        if (ch == QLatin1Char('-') || ch.isSpace())
            continue;
        result.append(ch.toUpper());
    }
    return result;
}

bool isValid(const QString &text)
{
    const QString code = normalize(text);

    switch (code.size()) {
    case 8:  // ISSN
    case 10: // ISBN-10
        return isValidMod11(code);
    case 13: {
        // 978/979 = книга (ISBN-13), 977 = периодично издание (ISSN в баркод).
        // Други префикси са баркодове на други стоки, не на издания.
        const QString prefix = code.left(3);
        const bool knownPrefix = prefix == QLatin1String("978")
                                 || prefix == QLatin1String("979")
                                 || prefix == QLatin1String("977");
        return knownPrefix && isValidEan13(code);
    }
    default:
        return false;
    }
}

} // namespace Isbn
