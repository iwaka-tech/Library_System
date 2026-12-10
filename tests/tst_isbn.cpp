// Тестове за проверката на ISBN/ISSN.
//
// Използва "data-driven" тест на Qt Test: функцията isValid_data()
// описва таблица с входни данни и очакван резултат, а isValid() се
// изпълнява веднъж за всеки ред. Така лесно се добавят нови случаи.

#include "isbn.h"

#include <QtTest>

class TestIsbn : public QObject
{
    Q_OBJECT

private slots:
    void normalize();
    void isValid_data();
    void isValid();
};

void TestIsbn::normalize()
{
    QCOMPARE(Isbn::normalize(QStringLiteral("978-0-306-40615-7")), QStringLiteral("9780306406157"));
    QCOMPARE(Isbn::normalize(QStringLiteral(" 0 8044 2957 x ")), QStringLiteral("080442957X"));
    QCOMPARE(Isbn::normalize(QString()), QString());
}

void TestIsbn::isValid_data()
{
    QTest::addColumn<QString>("code");
    QTest::addColumn<bool>("expected");

    // --- валидни ---
    QTest::newRow("ISBN-13")                << "978-0-306-40615-7" << true;
    QTest::newRow("ISBN-13 без тирета")     << "9780306406157"     << true;
    QTest::newRow("ISBN-10")                << "0-306-40615-2"     << true;
    QTest::newRow("ISBN-10 с X накрая")     << "0-8044-2957-X"     << true;
    QTest::newRow("ISBN-10 с малко x")      << "080442957x"        << true;
    QTest::newRow("ISSN")                   << "0317-8471"         << true;
    QTest::newRow("ISSN 2")                 << "2049-3630"         << true;
    QTest::newRow("ISSN като EAN-13 (977)") << "9770317847001"     << true;

    // --- невалидни ---
    QTest::newRow("ISBN-13 грешна контролна") << "978-0-306-40615-8" << false;
    QTest::newRow("ISBN-10 грешна контролна") << "0-306-40615-3"     << false;
    QTest::newRow("ISSN грешна контролна")    << "0317-8472"         << false;
    QTest::newRow("разменени цифри")          << "978-0-306-40651-7" << false;
    QTest::newRow("X не накрая")              << "0-8044-29X7-5"     << false;
    QTest::newRow("X в ISBN-13")              << "978030640615X"     << false;
    QTest::newRow("друг баркод (не книга)")   << "4006381333931"     << false;
    QTest::newRow("букви")                    << "97803064O6157"     << false; // буква O вместо 0
    QTest::newRow("грешна дължина")           << "12345"             << false;
    QTest::newRow("празно")                   << ""                  << false;
}

void TestIsbn::isValid()
{
    QFETCH(QString, code);
    QFETCH(bool, expected);
    QCOMPARE(Isbn::isValid(code), expected);
}

QTEST_GUILESS_MAIN(TestIsbn)
#include "tst_isbn.moc"
