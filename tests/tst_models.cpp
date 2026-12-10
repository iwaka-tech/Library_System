// Чисти unit тестове за малките помощни части: моделите (Material, Reader,
// Loan) и SqlUtil. Тук НЯМА база данни - проверява се само логиката на
// функциите, затова тестовете са най-бързи и най-лесни за разбиране.

#include "loan.h"
#include "material.h"
#include "reader.h"
#include "sqlutil.h"

#include <QtTest>

class TestModels : public QObject
{
    Q_OBJECT

private slots:
    // --- MaterialType / MaterialStatus ---
    void materialTypeDisplayName_data();
    void materialTypeDisplayName();
    void materialTypeAllCodesHaveNames();
    void materialStatusDisplayName_data();
    void materialStatusDisplayName();
    void newMaterialIsActive();

    // --- Reader / Loan ---
    void readerFullName();
    void readerIsAnonymizedOnlyWithDate();
    void loanIsReturnedOnlyWithDate();

    // --- SqlUtil ---
    void nullIfEmpty_data();
    void nullIfEmpty();
    void nullIfZero();
    void dateToSql();
    void dateFromSql_data();
    void dateFromSql();
    void dateRoundTrip();
    void setErrorAcceptsNullPointer();
};

// --- MaterialType / MaterialStatus -----------------------------------

void TestModels::materialTypeDisplayName_data()
{
    QTest::addColumn<QString>("code");
    QTest::addColumn<QString>("expected");
    QTest::newRow("книга") << MaterialType::Book << QStringLiteral("Книга");
    QTest::newRow("списание") << MaterialType::Magazine << QStringLiteral("Списание");
    QTest::newRow("друго") << MaterialType::Other << QStringLiteral("Друго");
    // Непознат код се показва както е - по-добре от празна клетка.
    QTest::newRow("непознат") << QStringLiteral("cd") << QStringLiteral("cd");
}

void TestModels::materialTypeDisplayName()
{
    QFETCH(QString, code);
    QFETCH(QString, expected);
    QCOMPARE(MaterialType::displayName(code), expected);
}

void TestModels::materialTypeAllCodesHaveNames()
{
    // Всеки код от менюто трябва да има текст за екрана, различен от кода.
    const QStringList codes = MaterialType::allCodes();
    QCOMPARE(codes.size(), 3);
    for (const QString &code : codes)
        QVERIFY2(MaterialType::displayName(code) != code, qPrintable(code));
}

void TestModels::materialStatusDisplayName_data()
{
    QTest::addColumn<QString>("code");
    QTest::addColumn<QString>("expected");
    QTest::newRow("в наличност") << MaterialStatus::Active << QStringLiteral("В наличност");
    QTest::newRow("изгубен") << MaterialStatus::Lost << QStringLiteral("Изгубен");
    QTest::newRow("бракуван") << MaterialStatus::WrittenOff << QStringLiteral("Бракуван");
    QTest::newRow("непознат") << QStringLiteral("xyz") << QStringLiteral("xyz");
}

void TestModels::materialStatusDisplayName()
{
    QFETCH(QString, code);
    QFETCH(QString, expected);
    QCOMPARE(MaterialStatus::displayName(code), expected);
}

void TestModels::newMaterialIsActive()
{
    // Стойността по подразбиране в структурата съвпада с DEFAULT в базата.
    QCOMPARE(Material().status, MaterialStatus::Active);
    QCOMPARE(Material().id, 0);
    QVERIFY(MaterialStatus::allCodes().contains(Material().status));
}

// --- Reader / Loan ---------------------------------------------------

void TestModels::readerFullName()
{
    Reader r;
    r.firstName = QStringLiteral("Мария");
    r.lastName = QStringLiteral("Петрова");
    QCOMPARE(r.fullName(), QStringLiteral("Мария Петрова"));
}

void TestModels::readerIsAnonymizedOnlyWithDate()
{
    Reader r;
    QVERIFY(!r.isAnonymized());
    r.anonymizedOn = QDate(2026, 12, 8);
    QVERIFY(r.isAnonymized());
}

void TestModels::loanIsReturnedOnlyWithDate()
{
    Loan loan;
    loan.loanDate = QDate(2026, 12, 1);
    loan.dueDate = QDate(2026, 12, 31);
    QVERIFY(!loan.isReturned());
    loan.returnDate = QDate(2026, 12, 10);
    QVERIFY(loan.isReturned());
}

// --- SqlUtil ---------------------------------------------------------

void TestModels::nullIfEmpty_data()
{
    QTest::addColumn<QString>("input");
    QTest::addColumn<bool>("isNull");
    QTest::addColumn<QString>("stored");
    QTest::newRow("празно") << QString() << true << QString();
    QTest::newRow("само интервали") << QStringLiteral("   ") << true << QString();
    QTest::newRow("текст") << QStringLiteral("Вазов") << false << QStringLiteral("Вазов");
    QTest::newRow("интервали около текста") << QStringLiteral("  Вазов ") << false << QStringLiteral("Вазов");
}

void TestModels::nullIfEmpty()
{
    QFETCH(QString, input);
    QFETCH(bool, isNull);
    QFETCH(QString, stored);
    const QVariant value = SqlUtil::nullIfEmpty(input);
    QCOMPARE(value.isNull(), isNull);
    if (!isNull)
        QCOMPARE(value.toString(), stored);
}

void TestModels::nullIfZero()
{
    QVERIFY(SqlUtil::nullIfZero(0).isNull());
    QVERIFY(SqlUtil::nullIfZero(-3).isNull());
    QCOMPARE(SqlUtil::nullIfZero(1894).toInt(), 1894);
}

void TestModels::dateToSql()
{
    // Формат ISO 'YYYY-MM-DD': подрежда се правилно и като текст.
    QCOMPARE(SqlUtil::dateToSql(QDate(2026, 3, 5)).toString(), QStringLiteral("2026-03-05"));
    QVERIFY(SqlUtil::dateToSql(QDate()).isNull());
}

void TestModels::dateFromSql_data()
{
    QTest::addColumn<QVariant>("value");
    QTest::addColumn<QDate>("expected");
    QTest::newRow("дата") << QVariant(QStringLiteral("2026-12-08")) << QDate(2026, 12, 8);
    QTest::newRow("NULL") << QVariant() << QDate();
    QTest::newRow("друг формат") << QVariant(QStringLiteral("08.12.2026")) << QDate();
    QTest::newRow("несъществуваща дата") << QVariant(QStringLiteral("2026-02-30")) << QDate();
}

void TestModels::dateFromSql()
{
    QFETCH(QVariant, value);
    QFETCH(QDate, expected);
    QCOMPARE(SqlUtil::dateFromSql(value), expected);
}

void TestModels::dateRoundTrip()
{
    // Каквото запишем, това трябва да прочетем - и в края на високосна година.
    for (const QDate &date : {QDate(2028, 2, 29), QDate(2026, 12, 31), QDate(1900, 1, 1)})
        QCOMPARE(SqlUtil::dateFromSql(SqlUtil::dateToSql(date)), date);
}

void TestModels::setErrorAcceptsNullPointer()
{
    // Извикващият може да не се интересува от съобщението (nullptr).
    SqlUtil::setError(nullptr, QStringLiteral("грешка")); // не трябва да се срине

    QString message;
    SqlUtil::setError(&message, QStringLiteral("грешка"));
    QCOMPARE(message, QStringLiteral("грешка"));
}

QTEST_GUILESS_MAIN(TestModels)
#include "tst_models.moc"
