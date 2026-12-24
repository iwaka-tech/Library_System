// Тестове за ReportExport: CSV (кавички, CSV injection, UTF-8 BOM) и HTML
// за печат/PDF (екраниране на текста). Не е нужна база данни - справката
// се сглобява на ръка.

#include "reportexport.h"

#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

class TestReportExport : public QObject
{
    Q_OBJECT

private slots:
    void csvField_data();
    void csvField();
    void toCsv_headerAndRows();
    void toCsv_commaSeparator();
    void saveCsv_writesUtf8WithBom();
    void saveCsv_badPathGivesError();
    void toHtml_escapesText();
    void toHtml_emptyReport();
    void suggestedFileName();

private:
    static Report sampleReport();
};

Report TestReportExport::sampleReport()
{
    Report report;
    report.title = QStringLiteral("Просрочени заемания");
    report.criteria = QStringLiteral("Всички");
    report.date = QDate(2026, 12, 8);
    report.fileStem = QStringLiteral("prosrocheni-zaemaniya");
    report.summary = QStringLiteral("Просрочени заемания: 2");
    report.headers = {QStringLiteral("Заглавие"), QStringLiteral("Просрочие (дни)")};
    report.rows = {{QStringLiteral("Под игото"), QStringLiteral("5")},
                   {QStringLiteral("Тютюн; том 1"), QStringLiteral("0")}};
    report.numericColumns = {1};
    report.alertColumn = 1;
    return report;
}

void TestReportExport::csvField_data()
{
    QTest::addColumn<QString>("value");
    QTest::addColumn<QString>("expected");

    QTest::newRow("обикновен текст") << QStringLiteral("Под игото") << QStringLiteral("Под игото");
    QTest::newRow("празно") << QString() << QString();
    QTest::newRow("разделител") << QStringLiteral("Тютюн; том 1") << QStringLiteral("\"Тютюн; том 1\"");
    QTest::newRow("кавички") << QStringLiteral("Книга \"Х\"") << QStringLiteral("\"Книга \"\"Х\"\"\"");
    QTest::newRow("нов ред") << QStringLiteral("ред1\nред2") << QStringLiteral("\"ред1\nред2\"");
    QTest::newRow("запетая не се огражда") << QStringLiteral("Вазов, Иван") << QStringLiteral("Вазов, Иван");
    // CSV injection - Excel не трябва да изпълни това като формула.
    QTest::newRow("формула =") << QStringLiteral("=HYPERLINK(\"x\")") << QStringLiteral("\"'=HYPERLINK(\"\"x\"\")\"");
    QTest::newRow("формула +") << QStringLiteral("+359 888") << QStringLiteral("'+359 888");
    QTest::newRow("формула -") << QStringLiteral("-2+3") << QStringLiteral("'-2+3");
    QTest::newRow("формула @") << QStringLiteral("@SUM(A1)") << QStringLiteral("'@SUM(A1)");
    QTest::newRow("= по средата е безопасно") << QStringLiteral("a=b") << QStringLiteral("a=b");
}

void TestReportExport::csvField()
{
    QFETCH(QString, value);
    QFETCH(QString, expected);
    QCOMPARE(ReportExport::csvField(value), expected);
}

void TestReportExport::toCsv_headerAndRows()
{
    const QString csv = ReportExport::toCsv(sampleReport());
    QCOMPARE(csv, QStringLiteral("Заглавие;Просрочие (дни)\r\n"
                                 "Под игото;5\r\n"
                                 "\"Тютюн; том 1\";0\r\n"));
}

// Excel с американски регионални настройки очаква запетая.
void TestReportExport::toCsv_commaSeparator()
{
    QCOMPARE(ReportExport::toCsv(sampleReport(), ','), QStringLiteral("Заглавие,Просрочие (дни)\r\n"
                                                                     "Под игото,5\r\n"
                                                                     "Тютюн; том 1,0\r\n"));
    QCOMPARE(ReportExport::csvField(QStringLiteral("а, б"), ','), QStringLiteral("\"а, б\""));
    QVERIFY(ReportExport::systemCsvSeparator() == ';' || ReportExport::systemCsvSeparator() == ',');
}

void TestReportExport::saveCsv_writesUtf8WithBom()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("справка.csv"));

    QString error;
    QVERIFY2(ReportExport::saveCsv(sampleReport(), path, &error), qPrintable(error));

    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray bytes = file.readAll();
    QVERIFY(bytes.startsWith("\xEF\xBB\xBF"));
    QCOMPARE(QString::fromUtf8(bytes.mid(3)),
             ReportExport::toCsv(sampleReport(), ReportExport::systemCsvSeparator()));
}

void TestReportExport::saveCsv_badPathGivesError()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    // Папка, която не съществува.
    const QString path = dir.filePath(QStringLiteral("няма-такава-папка/справка.csv"));

    QString error;
    QVERIFY(!ReportExport::saveCsv(sampleReport(), path, &error));
    QVERIFY(!error.isEmpty());
}

void TestReportExport::toHtml_escapesText()
{
    Report report = sampleReport();
    report.title = QStringLiteral("<script>alert(1)</script>");
    report.rows.first()[0] = QStringLiteral("Книга <b>удебелена</b> & \"кавички\"");

    const QString html = ReportExport::toHtml(report);
    QVERIFY(!html.contains(QStringLiteral("<script>")));
    QVERIFY(html.contains(QStringLiteral("&lt;script&gt;")));
    QVERIFY(html.contains(QStringLiteral("Книга &lt;b&gt;удебелена&lt;/b&gt; &amp; &quot;кавички&quot;")));
}

void TestReportExport::toHtml_emptyReport()
{
    Report report = sampleReport();
    report.rows.clear();
    const QString html = ReportExport::toHtml(report);
    QVERIFY(html.contains(QStringLiteral("Няма данни")));
    QVERIFY(html.contains(QStringLiteral("08.12.2026")));
    // Заглавният ред на таблицата е в <thead>, за да се повтаря на всяка страница.
    QVERIFY(html.contains(QStringLiteral("<thead>")));
}

void TestReportExport::suggestedFileName()
{
    QCOMPARE(ReportExport::suggestedFileName(sampleReport(), QStringLiteral("pdf")),
             QStringLiteral("prosrocheni-zaemaniya-2026-12-08.pdf"));
}

QTEST_GUILESS_MAIN(TestReportExport)
#include "tst_reportexport.moc"
