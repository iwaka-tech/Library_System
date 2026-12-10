// Тестове за LoanRules: срок на заемане (БП-3) и просрочие (БП-4).
// Това са чисти функции - без база данни, затова тестовете са най-простите.

#include "loanrules.h"
#include "material.h"

#include <QtTest>

class TestLoanRules : public QObject
{
    Q_OBJECT

private slots:
    void loanPeriodDays_data();
    void loanPeriodDays();
    void dueDate_data();
    void dueDate();
    void overdueDays_data();
    void overdueDays();
};

void TestLoanRules::loanPeriodDays_data()
{
    QTest::addColumn<QString>("type");
    QTest::addColumn<int>("days");

    QTest::newRow("книга") << MaterialType::Book << 30;
    QTest::newRow("списание") << MaterialType::Magazine << 7;
    QTest::newRow("друго") << MaterialType::Other << 14;
    QTest::newRow("непознат вид") << QStringLiteral("cd") << 14;
}

void TestLoanRules::loanPeriodDays()
{
    QFETCH(QString, type);
    QFETCH(int, days);
    QCOMPARE(LoanRules::loanPeriodDays(type), days);
}

void TestLoanRules::dueDate_data()
{
    QTest::addColumn<QString>("type");
    QTest::addColumn<QDate>("from");
    QTest::addColumn<QDate>("expected");

    QTest::newRow("книга, обикновен ден") << MaterialType::Book << QDate(2026, 12, 8) << QDate(2027, 1, 7);
    QTest::newRow("списание") << MaterialType::Magazine << QDate(2026, 12, 8) << QDate(2026, 12, 15);
    QTest::newRow("през края на годината") << MaterialType::Other << QDate(2026, 12, 25) << QDate(2027, 1, 8);
    QTest::newRow("февруари, невисокосна") << MaterialType::Book << QDate(2027, 2, 1) << QDate(2027, 3, 3);
    QTest::newRow("февруари, високосна") << MaterialType::Book << QDate(2028, 2, 1) << QDate(2028, 3, 2);
}

void TestLoanRules::dueDate()
{
    QFETCH(QString, type);
    QFETCH(QDate, from);
    QFETCH(QDate, expected);
    QCOMPARE(LoanRules::dueDate(type, from), expected);
}

void TestLoanRules::overdueDays_data()
{
    QTest::addColumn<QDate>("due");
    QTest::addColumn<QDate>("end");
    QTest::addColumn<int>("expected");

    const QDate due(2026, 12, 10);
    // Граничните стойности - точно там се правят грешките "с едно".
    QTest::newRow("върнат в деня на срока") << due << due << 0;
    QTest::newRow("един ден след срока") << due << due.addDays(1) << 1;
    QTest::newRow("преди срока") << due << due.addDays(-5) << 0;
    QTest::newRow("през края на месеца") << QDate(2026, 11, 28) << QDate(2026, 12, 3) << 5;
    QTest::newRow("29 февруари") << QDate(2028, 2, 27) << QDate(2028, 3, 1) << 3;
}

void TestLoanRules::overdueDays()
{
    QFETCH(QDate, due);
    QFETCH(QDate, end);
    QFETCH(int, expected);
    QCOMPARE(LoanRules::overdueDays(due, end), expected);
}

QTEST_GUILESS_MAIN(TestLoanRules)
#include "tst_loanrules.moc"
