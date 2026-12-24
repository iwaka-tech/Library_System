// Тестове за внасянето на каталог от CSV.

#include "catalogimport.h"
#include "categoryrepository.h"
#include "database.h"
#include "editionrepository.h"

#include <QTemporaryDir>
#include <QtTest>

class TestCatalogImport : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup() { Database::close(); }

    void parseCsv_data();
    void parseCsv();
    void detectDelimiter();
    void decodeUtf8AndCp1251();

    void previewAndImport();
    void englishHeadersAndCommas();
    void rowErrorsAreReported();
    void missingFileColumnIsRejected();
    void newCategoryIsCreatedOnce();
    void templateIsValidCsv_data();
    void templateIsValidCsv();

private:
    QString write(const QString &name, const QByteArray &data);
    QTemporaryDir m_dir;
    QString m_store;
};

void TestCatalogImport::init()
{
    QVERIFY(Database::open(QStringLiteral(":memory:"), nullptr));
    m_store = m_dir.filePath(QStringLiteral("store-%1").arg(QRandomGenerator::global()->generate()));
}

QString TestCatalogImport::write(const QString &name, const QByteArray &data)
{
    const QString path = m_dir.filePath(name);
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    if (f.open(QIODevice::WriteOnly))
        f.write(data);
    return path;
}

void TestCatalogImport::parseCsv_data()
{
    QTest::addColumn<QString>("text");
    QTest::addColumn<QList<QStringList>>("rows");
    QTest::newRow("прост") << "a;b\n1;2" << QList<QStringList>{{"a", "b"}, {"1", "2"}};
    QTest::newRow("CRLF и празни редове") << "a;b\r\n\r\n1;2\r\n" << QList<QStringList>{{"a", "b"}, {"1", "2"}};
    QTest::newRow("кавички с ;") << "\"x;y\";z" << QList<QStringList>{{"x;y", "z"}};
    QTest::newRow("двойна кавичка") << "\"казва \"\"здравей\"\"\"" << QList<QStringList>{{"казва \"здравей\""}};
    QTest::newRow("нов ред в поле") << "\"ред 1\nред 2\";b" << QList<QStringList>{{"ред 1\nред 2", "b"}};
    QTest::newRow("празни полета") << ";;\n" << QList<QStringList>{{"", "", ""}};
    QTest::newRow("без нов ред накрая") << "a" << QList<QStringList>{{"a"}};
}

void TestCatalogImport::parseCsv()
{
    QFETCH(QString, text);
    QFETCH(QList<QStringList>, rows);
    QCOMPARE(CatalogImport::parseCsv(text, QLatin1Char(';')), rows);
}

void TestCatalogImport::detectDelimiter()
{
    QCOMPARE(CatalogImport::detectDelimiter("файл;заглавие;автор"), QChar(';'));
    QCOMPARE(CatalogImport::detectDelimiter("file,title,author"), QChar(','));
}

void TestCatalogImport::decodeUtf8AndCp1251()
{
    QCOMPARE(CatalogImport::decode("\xEF\xBB\xBF" + QStringLiteral("Под игото").toUtf8()), QStringLiteral("Под игото"));
    // "Под игото" в Windows-1251 (както го записва Excel на български)
    QCOMPARE(CatalogImport::decode(QByteArray::fromHex("cfeee420e8e3eef2ee")), QStringLiteral("Под игото"));
    QCOMPARE(CatalogImport::decode(QByteArray::fromHex("a8b8b9")), QStringLiteral("Ёё№"));
}

void TestCatalogImport::previewAndImport()
{
    write("books/vazov.txt", "Текст на романа");
    write("books/lekcii.txt", "Лекции");
    const QString csv = write("katalog.csv", "\xEF\xBB\xBF" + QStringLiteral(
        "Файл;Заглавие;Автор;Категория;Година\n"
        "books\\vazov.txt;Под игото;Иван Вазов;художествена литература;1894\n"
        "books/lekcii.txt;;;Учебници;\n").toUtf8());
    EditionRepository repo{FileStore(m_store)};
    QString error;
    QList<ImportRow> rows = CatalogImport::preview(csv, repo, &error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(rows.size(), 2);
    QVERIFY2(rows[0].error.isEmpty(), qPrintable(rows[0].error));
    QCOMPARE(rows[0].line, 2);
    QCOMPARE(rows[0].edition.title, QStringLiteral("Под игото"));
    QCOMPARE(rows[0].edition.year, 1894);
    QVERIFY(!rows[0].newCategory); // съществуваща категория, с други главни/малки букви
    QCOMPARE(rows[1].edition.title, QStringLiteral("lekcii")); // от името на файла
    QVERIFY(repo.search({}).isEmpty());                         // прегледът не записва

    QCOMPARE(CatalogImport::importRows(rows, repo), 2);
    QCOMPARE(repo.search({}).size(), 2);
    QCOMPARE(repo.search({QStringLiteral("вазов"), 0, {}}).first().categoryName, QStringLiteral("Художествена литература"));
}

void TestCatalogImport::englishHeadersAndCommas()
{
    write("a.txt", "A");
    const QString csv = write("en.csv", "file,title,author\n\"a.txt\",\"Algebra, vol. 1\",Smith\n");
    EditionRepository repo{FileStore(m_store)};
    QList<ImportRow> rows = CatalogImport::preview(csv, repo, nullptr);
    QCOMPARE(rows.size(), 1);
    QCOMPARE(rows[0].edition.title, QStringLiteral("Algebra, vol. 1"));
    QCOMPARE(rows[0].edition.author, QStringLiteral("Smith"));
}

void TestCatalogImport::rowErrorsAreReported()
{
    write("ok.txt", "OK");
    write("dup.txt", "OK"); // същото съдържание
    write("fake.pdf", "not a pdf");
    const QString csv = write("errors.csv", QStringLiteral(
        "файл;заглавие;година;isbn\n"
        "ok.txt;Добър;;\n"
        ";Без файл;;\n"
        "missing.txt;Няма го;;\n"
        "fake.pdf;Фалшив;;\n"
        "dup.txt;Дубликат;;\n"
        "ok.txt;Грешна година;абв;\n"
        "ok.txt;Бъдеща;3000;\n").toUtf8());
    EditionRepository repo{FileStore(m_store)};
    QList<ImportRow> rows = CatalogImport::preview(csv, repo, nullptr);
    QCOMPARE(rows.size(), 7);
    QVERIFY(rows[0].error.isEmpty());
    QVERIFY(rows[1].error.contains(QStringLiteral("Не е посочен")));
    QVERIFY(rows[2].error.contains(QStringLiteral("не е намерен")));
    QVERIFY(rows[3].error.contains("PDF"));
    QVERIFY(rows[4].error.contains(QStringLiteral("по-горе")));
    QVERIFY(!rows[5].error.isEmpty()); // същият файл - вече по-горе
    QVERIFY(!rows[6].error.isEmpty());
    QCOMPARE(CatalogImport::importRows(rows, repo), 1); // само редовете без грешка
}

void TestCatalogImport::missingFileColumnIsRejected()
{
    const QString csv = write("nofile.csv", "заглавие;автор\nX;Y\n");
    QString error;
    QVERIFY(CatalogImport::preview(csv, EditionRepository(FileStore(m_store)), &error).isEmpty());
    QVERIFY(error.contains(QStringLiteral("файл")));
    QVERIFY(CatalogImport::preview(m_dir.filePath("none.csv"), EditionRepository(FileStore(m_store)), &error).isEmpty());
}

void TestCatalogImport::newCategoryIsCreatedOnce()
{
    write("1.txt", "1");
    write("2.txt", "2");
    const QString csv = write("cat.csv", QStringLiteral("файл;категория\n1.txt;Медицина\n2.txt;МЕДИЦИНА\n").toUtf8());
    EditionRepository repo{FileStore(m_store)};
    QList<ImportRow> rows = CatalogImport::preview(csv, repo, nullptr);
    QVERIFY(rows[0].newCategory && rows[1].newCategory);
    const int before = int(CategoryRepository().all().size());
    QCOMPARE(CatalogImport::importRows(rows, repo), 2);
    QCOMPARE(CategoryRepository().all().size(), before + 1);
    QCOMPARE(rows[0].edition.categoryId, rows[1].edition.categoryId);
}

void TestCatalogImport::templateIsValidCsv_data()
{
    QTest::addColumn<QChar>("delimiter");
    QTest::newRow("bg Windows") << QChar(';');
    QTest::newRow("en-US Windows") << QChar(',');
}

void TestCatalogImport::templateIsValidCsv()
{
    QFETCH(QChar, delimiter);
    const QString csv = CatalogImport::templateCsv(delimiter);
    QCOMPARE(CatalogImport::detectDelimiter(csv.section('\n', 0, 0)), delimiter); // програмата го познава сама
    const QList<QStringList> rows = CatalogImport::parseCsv(csv, delimiter);
    QCOMPARE(rows.size(), 3);
    QCOMPARE(rows.first().first(), QStringLiteral("файл"));
    for (const QStringList &row : rows)
        QCOMPARE(row.size(), 9);
    // описание с ; и , - кавичките го пазят цяло и при двата разделителя
    QCOMPARE(rows[2][8], QStringLiteral("Лекции за 1 курс; включва упражнения, тестове"));
}

QTEST_GUILESS_MAIN(TestCatalogImport)
#include "tst_catalogimport.moc"
