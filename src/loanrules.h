#pragma once

#include <QDate>
#include <QString>

// Правилата за заемане като "чисти" функции: без база данни и без
// прозорци - получават стойности и връщат резултат. Затова се тестват
// най-лесно, а промяна на правило (напр. друг срок) е на едно място.
namespace LoanRules {

// БП-9: най-много толкова невърнати материала у един читател.
constexpr int MaxActiveLoans = 5;

// БП-11: най-много толкова подновявания на едно заемане.
constexpr int MaxRenewals = 2;

// БП-3: срок за заем в дни според вида на материала:
// книга - 30, списание - 7, друго - 14.
int loanPeriodDays(const QString &materialType);

// Срок за връщане = начална дата + срока за вида материал.
QDate dueDate(const QString &materialType, const QDate &from);

// БП-4: дни просрочие към дадена дата (реалното връщане или днес).
// 0, ако endDate е преди или на самия срок - в последния ден още не е просрочено.
int overdueDays(const QDate &dueDate, const QDate &endDate);

} // namespace LoanRules
