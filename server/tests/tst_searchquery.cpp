// Тестове: как се разбира написаното в полето за търсене (searchquery.h).

#include "searchquery.h"

#include <QtTest>

class TestSearchQuery : public QObject
{
    Q_OBJECT

private slots:
    void understandsText_data();
    void understandsText();
    void nothingToSearch_data();
    void nothingToSearch();
    void recognizesDoi_data();
    void recognizesDoi();
    void eachDatabaseWritesItsOwnWay();
    void signatureIgnoresOrder();
};

void TestSearchQuery::understandsText_data()
{
    QTest::addColumn<QString>("text");
    QTest::addColumn<QString>("expected");

    QTest::newRow("думи") << "овче мляко" << "овче мляко";
    QTest::newRow("фраза") << "\"machine learning\" sheep" << "\"machine learning\" sheep";
    QTest::newRow("български кавички") << "„машинно обучение“" << "\"машинно обучение\"";
    QTest::newRow("оператори") << "sheep AND (goat OR cattle)" << "sheep AND (goat OR cattle)";
    QTest::newRow("без") << "brucellosis NOT cattle NOT goat" << "brucellosis NOT cattle NOT goat";
    QTest::newRow("смесени") << "sheep OR goat NOT wool" << "sheep OR (goat NOT wool)";
    // Малките букви са обикновен текст, а не оператори.
    QTest::newRow("малки букви") << "salt and pepper or not" << "salt pepper";

    // Знаците, които значат нещо в някоя база, само разделят думите.
    QTest::newRow("чужд синтаксис") << "TITLE(milk) = [sheep]" << "TITLE milk sheep";
    QTest::newRow("липсваща скоба") << "(sheep OR goat" << "sheep OR goat";
    QTest::newRow("излишна скоба") << "sheep) goat" << "sheep goat";
    QTest::newRow("липсваща кавичка") << "\"sheep goat" << "sheep goat";
    QTest::newRow("висящ оператор") << "sheep AND" << "sheep";
    QTest::newRow("препинателни") << "sheep, goats; milk." << "sheep goats milk";

    // Знаците, които СА смисълът на думата.
    QTest::newRow("c++") << "c++ програмиране" << "c++ програмиране";
    QTest::newRow("C++17") << "C++17" << "C++17";
    QTest::newRow("C#") << "C#." << "C#";
    QTest::newRow("йон") << "Na+ channel" << "Na channel";
    QTest::newRow("точка в дума") << "node.js" << "node.js";
    QTest::newRow("апостроф") << "Crohn's disease" << "Crohn's disease";
    QTest::newRow("тире") << "COVID-19 -" << "COVID-19";
    QTest::newRow("всякакво окончание") << "bruc* br*" << "bruc* br";
}

void TestSearchQuery::understandsText()
{
    QFETCH(QString, text);
    QFETCH(QString, expected);
    SearchQuery q;
    QVERIFY(q.setText(text));
    QVERIFY(q.words.has_value());
    QCOMPARE(writeSearch(*q.words), expected);
}

void TestSearchQuery::nothingToSearch_data()
{
    QTest::addColumn<QString>("text");
    QTest::newRow("празно") << "   ";
    QTest::newRow("само оператори") << "AND OR";
    QTest::newRow("само знаци") << "()[]\"\"++";
    QTest::newRow("само изключване") << "NOT sheep";
}

void TestSearchQuery::nothingToSearch()
{
    QFETCH(QString, text);
    SearchQuery q;
    QVERIFY(!q.setText(text));
}

void TestSearchQuery::recognizesDoi_data()
{
    QTest::addColumn<QString>("text");
    QTest::addColumn<QString>("doi");
    QTest::newRow("само") << "10.1016/S0140-6736(20)30183-5" << "10.1016/S0140-6736(20)30183-5";
    QTest::newRow("doi:") << "DOI: 10.1002/jbio.70317." << "10.1002/jbio.70317";
    QTest::newRow("връзка") << "https://doi.org/10.1002/jbio.70317" << "10.1002/jbio.70317";
    QTest::newRow("не е") << "sheep 10.1002/jbio.70317" << "";
}

void TestSearchQuery::recognizesDoi()
{
    QFETCH(QString, text);
    QFETCH(QString, doi);
    SearchQuery q;
    QVERIFY(q.setText(text));
    QCOMPARE(q.doi, doi);
    QCOMPARE(q.words.has_value(), doi.isEmpty());
}

void TestSearchQuery::eachDatabaseWritesItsOwnWay()
{
    SearchQuery q;
    QVERIFY(q.setText(QStringLiteral("milk \"fatty acids\" NOT (goat OR cow)")));
    SearchSyntax cql;
    cql.word = [](const QString &w) { return QStringLiteral("any=%1").arg(w); };
    cql.phrase = [](const QString &p) { return QStringLiteral("exact=<%1>").arg(p); };
    cql.words = QStringLiteral(" and ");
    cql.orOperator = QStringLiteral(" or ");
    cql.notOperator = QStringLiteral(" not ");
    QCOMPARE(writeSearch(*q.words, cql), QStringLiteral("(any=milk and exact=<fatty acids>) not (any=goat or any=cow)"));
}

void TestSearchQuery::signatureIgnoresOrder()
{
    SearchQuery a, b;
    a.setText(QStringLiteral("Овче  мляко"));
    b.setText(QStringLiteral("овче мляко"));
    a.types = {QStringLiteral("article"), QStringLiteral("book")};
    b.types = {QStringLiteral("book"), QStringLiteral("article")};
    QCOMPARE(a.signature(), b.signature());
    b.page = 2;
    QVERIFY(a.signature() != b.signature());
}

QTEST_APPLESS_MAIN(TestSearchQuery)
#include "tst_searchquery.moc"
