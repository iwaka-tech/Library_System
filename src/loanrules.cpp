#include "loanrules.h"

#include "material.h"

#include <algorithm>

namespace LoanRules {

int loanPeriodDays(const QString &materialType)
{
    if (materialType == MaterialType::Book)
        return 30;
    if (materialType == MaterialType::Magazine)
        return 7; // списанията са търсени и остаряват бързо - по-кратък срок
    return 14;    // "друго" и всеки непознат вид
}

QDate dueDate(const QString &materialType, const QDate &from)
{
    // QDate::addDays се грижи за края на месеца и високосните години.
    return from.addDays(loanPeriodDays(materialType));
}

int overdueDays(const QDate &dueDate, const QDate &endDate)
{
    // daysTo е положително, ако endDate е СЛЕД dueDate.
    // std::max(0, ...) - върнато преди срока не дава "отрицателно просрочие".
    return static_cast<int>(std::max<qint64>(0, dueDate.daysTo(endDate)));
}

} // namespace LoanRules
