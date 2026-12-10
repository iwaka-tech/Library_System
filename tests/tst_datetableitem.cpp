// Unit тест за DateTableItem - клетката с дата в таблиците на прозорците.
// Проверява формата на показване и подреждането при клик върху колоната.

#include "datetableitem.h"

#include <QTableWidget>
#include <QtTest>

class TestDateTableItem : public QObject
{
    Q_OBJECT

private slots:
    void showsBulgarianFormat();
    void invalidDateIsEmpty();
    void comparesByDateNotByText();
    void tableSortsChronologically();
};

void TestDateTableItem::showsBulgarianFormat()
{
    // Независимо от езика на Windows - винаги дд.ММ.гггг.
    QCOMPARE(DateTableItem(QDate(2026, 3, 5)).text(), QStringLiteral("05.03.2026"));
}

void TestDateTableItem::invalidDateIsEmpty()
{
    // Невърнато заемане няма дата на връщане -> празна клетка.
    QCOMPARE(DateTableItem(QDate()).text(), QString());
}

void TestDateTableItem::comparesByDateNotByText()
{
    // Като текст "10.01.2027" < "26.11.2026" (защото '1' < '2'),
    // но като дата е обратното.
    const DateTableItem january(QDate(2027, 1, 10));
    const DateTableItem november(QDate(2026, 11, 26));
    QVERIFY(january.text() < november.text());
    QVERIFY(november < january);
    QVERIFY(!(january < november));

    // Празната дата е най-отпред при възходящ ред.
    QVERIFY(DateTableItem(QDate()) < november);
}

void TestDateTableItem::tableSortsChronologically()
{
    QTableWidget table(3, 1);
    table.setItem(0, 0, new DateTableItem(QDate(2027, 1, 10)));
    table.setItem(1, 0, new DateTableItem(QDate(2026, 11, 26)));
    table.setItem(2, 0, new DateTableItem(QDate(2026, 12, 1)));

    table.sortItems(0, Qt::AscendingOrder);
    QCOMPARE(table.item(0, 0)->text(), QStringLiteral("26.11.2026"));
    QCOMPARE(table.item(1, 0)->text(), QStringLiteral("01.12.2026"));
    QCOMPARE(table.item(2, 0)->text(), QStringLiteral("10.01.2027"));
}

// QTEST_MAIN (а не GUILESS): QTableWidget е прозоречен клас и иска QApplication.
QTEST_MAIN(TestDateTableItem)
#include "tst_datetableitem.moc"
