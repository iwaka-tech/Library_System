#pragma once

// Малки помощни функции, общи за всички repository класове.
// "inline" позволява дефиницията да е в .h файла, без грешка
// "multiple definition" при свързване.

#include <QDate>
#include <QString>
#include <QVariant>

namespace SqlUtil {

// Записва съобщението, само ако извикващият е подал къде да го запишем.
inline void setError(QString *errorMessage, const QString &text)
{
    if (errorMessage)
        *errorMessage = text;
}

// Празен текст се записва като NULL ("няма стойност"), а не като ''.
inline QVariant nullIfEmpty(const QString &text)
{
    const QString trimmed = text.trimmed();
    return trimmed.isEmpty() ? QVariant() : QVariant(trimmed);
}

// 0 означава "няма стойност" -> NULL в базата.
inline QVariant nullIfZero(int value)
{
    return value > 0 ? QVariant(value) : QVariant();
}

// Дата -> текст 'YYYY-MM-DD' за базата; невалидна (празна) дата -> NULL.
inline QVariant dateToSql(const QDate &date)
{
    return date.isValid() ? QVariant(date.toString(Qt::ISODate)) : QVariant();
}

// Текст 'YYYY-MM-DD' от базата -> дата; NULL -> невалидна QDate.
inline QDate dateFromSql(const QVariant &value)
{
    return QDate::fromString(value.toString(), Qt::ISODate);
}

} // namespace SqlUtil
