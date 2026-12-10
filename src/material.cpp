#include "material.h"

namespace MaterialType {

QStringList allCodes()
{
    return {Book, Magazine, Other};
}

QString displayName(const QString &code)
{
    if (code == Book)
        return QStringLiteral("Книга");
    if (code == Magazine)
        return QStringLiteral("Списание");
    if (code == Other)
        return QStringLiteral("Друго");
    return code;
}

} // namespace MaterialType

namespace MaterialStatus {

QStringList allCodes()
{
    return {Active, Lost, WrittenOff};
}

QString displayName(const QString &code)
{
    if (code == Active)
        return QStringLiteral("В наличност");
    if (code == Lost)
        return QStringLiteral("Изгубен");
    if (code == WrittenOff)
        return QStringLiteral("Бракуван");
    return code;
}

} // namespace MaterialStatus
