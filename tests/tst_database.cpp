// Тестове за класа Database и за правилата, заложени в схемата.
// Всеки тест работи с нова празна база в паметта (":memory:"), така че
// тестовете не зависят един от друг и не пипат истинската база.

#include "database.h"

#include <QSet>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

class TestDatabase : public QObject
{
    Q_OBJECT

private slots:
    // init() и cleanup() се изпълняват преди и след ВСЕКИ тест.
    void init();
    void cleanup();

    void createsAllTables();
    void foreignKeysAreEnabled();
    void openingTwiceKeepsData();
    void upgradesDatabaseFromOlderVersion();
    void splitIgnoresSemicolonsInComments();
    void cannotLoanBorrowedMaterial();
    void canLoanAgainAfterReturn();

    void defaultFilePathIsInAppData();
    void openRejectsFileThatIsNotADatabase();
};

void TestDatabase::init()
{
    QString error;
    QVERIFY2(Database::open(QStringLiteral(":memory:"), &error), qPrintable(error));
}

void TestDatabase::cleanup()
{
    Database::close();
}

void TestDatabase::createsAllTables()
{
    QSqlQuery query(QStringLiteral("SELECT name FROM sqlite_master WHERE type = 'table'"));
    QSet<QString> tables;
    while (query.next())
        tables.insert(query.value(0).toString());

    const QSet<QString> expected{"categories", "materials", "readers", "loans", "librarians", "e_resources", "e_editions", "student_fields", "students", "student_values", "reading_sessions"};
    QCOMPARE(tables, expected);
}

void TestDatabase::foreignKeysAreEnabled()
{
    QSqlQuery query(QStringLiteral("PRAGMA foreign_keys"));
    QVERIFY(query.next());
    QCOMPARE(query.value(0).toInt(), 1);
}

void TestDatabase::openingTwiceKeepsData()
{
    // "IF NOT EXISTS" в схемата: повторното отваряне на същия файл
    // не трябва да трие или да чупи съществуващите данни.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("test.db"));
    QString error;

    QVERIFY2(Database::open(path, &error), qPrintable(error));
    QVERIFY(QSqlQuery().exec(QStringLiteral("INSERT INTO categories(name) VALUES ('Роман')")));
    QSqlQuery countBefore(QStringLiteral("SELECT COUNT(*) FROM categories"));
    QVERIFY(countBefore.next());
    const int categoriesBefore = countBefore.value(0).toInt();
    countBefore.finish();
    Database::close();

    QVERIFY2(Database::open(path, &error), qPrintable(error));
    // Добавената категория е запазена, а началните (seed.sql) не са дублирани.
    QSqlQuery query(QStringLiteral("SELECT COUNT(*) FROM categories"));
    QVERIFY(query.next());
    QCOMPARE(query.value(0).toInt(), categoriesBefore);

    // Затваряме, преди dir да изтрие временната папка - Windows не
    // позволява изтриване на файл, който още е отворен.
    query.finish();
    Database::close();
}

void TestDatabase::upgradesDatabaseFromOlderVersion()
{
    // Създаваме файл с таблица materials, каквато беше в първата версия
    // (без колоните isbn и status) и с един материал в нея.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("old.db"));
    {
        QSqlDatabase old = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("old"));
        old.setDatabaseName(path);
        QVERIFY(old.open());
        QSqlQuery query(old);
        QVERIFY(query.exec(QStringLiteral(
            "CREATE TABLE materials (id INTEGER PRIMARY KEY, inventory_no TEXT NOT NULL UNIQUE,"
            " type TEXT NOT NULL, title TEXT NOT NULL, author TEXT, category_id INTEGER,"
            " year INTEGER, location TEXT)")));
        QVERIFY(query.exec(QStringLiteral(
            "INSERT INTO materials (inventory_no, type, title) VALUES ('INV-1', 'book', 'Стара книга')")));
        old.close();
    }
    QSqlDatabase::removeDatabase(QStringLiteral("old"));

    // Отваряме я с текущата версия на програмата.
    QString error;
    QVERIFY2(Database::open(path, &error), qPrintable(error));

    // Новите колони са добавени, а старият материал е запазен
    // и е получил стойността по подразбиране за статус.
    QSqlQuery query(QStringLiteral("SELECT title, isbn, status FROM materials"));
    QVERIFY(query.next());
    QCOMPARE(query.value(0).toString(), QStringLiteral("Стара книга"));
    QVERIFY(query.value(1).isNull());
    QCOMPARE(query.value(2).toString(), QStringLiteral("active"));

    query.finish();
    Database::close();
}

void TestDatabase::splitIgnoresSemicolonsInComments()
{
    const QString script = QStringLiteral(
        "-- коментар; с точка и запетая\n"
        "CREATE TABLE a (x INTEGER); -- още един; коментар\n"
        "\n"
        "CREATE TABLE b (y TEXT);\n");

    const QStringList statements = Database::splitSqlScript(script);
    QCOMPARE(statements.size(), 2);
    QCOMPARE(statements.at(0), QStringLiteral("CREATE TABLE a (x INTEGER)"));
    QCOMPARE(statements.at(1), QStringLiteral("CREATE TABLE b (y TEXT)"));
}

// Помощна функция: създава един материал (id = 1) и един читател (id = 1).
static void insertMaterialAndReader()
{
    QSqlQuery query;
    QVERIFY(query.exec(QStringLiteral(
        "INSERT INTO materials(inventory_no, type, title) VALUES ('INV-1', 'book', 'Под игото')")));
    QVERIFY(query.exec(QStringLiteral(
        "INSERT INTO readers(reader_no, first_name, last_name) VALUES ('R-1', 'Мария', 'Петрова')")));
}

void TestDatabase::cannotLoanBorrowedMaterial()
{
    insertMaterialAndReader();
    QSqlQuery query;
    QVERIFY(query.exec(QStringLiteral(
        "INSERT INTO loans(material_id, reader_id, loan_date, due_date) "
        "VALUES (1, 1, '2026-12-01', '2026-12-31')")));

    // БП-1: второ заемане на същия, още невърнат материал - базата отказва.
    QVERIFY(!query.exec(QStringLiteral(
        "INSERT INTO loans(material_id, reader_id, loan_date, due_date) "
        "VALUES (1, 1, '2026-12-02', '2027-01-01')")));
}

void TestDatabase::canLoanAgainAfterReturn()
{
    insertMaterialAndReader();
    QSqlQuery query;
    QVERIFY(query.exec(QStringLiteral(
        "INSERT INTO loans(material_id, reader_id, loan_date, due_date, return_date) "
        "VALUES (1, 1, '2026-12-01', '2026-12-31', '2026-12-10')")));

    // Върнатото заемане е история и не пречи на ново заемане.
    QVERIFY(query.exec(QStringLiteral(
        "INSERT INTO loans(material_id, reader_id, loan_date, due_date) "
        "VALUES (1, 1, '2026-12-11', '2027-01-10')")));
}


void TestDatabase::defaultFilePathIsInAppData()
{
    const QString path = Database::defaultFilePath();
    QVERIFY2(QFileInfo(path).isAbsolute(), qPrintable(path));
    QCOMPARE(QFileInfo(path).fileName(), QStringLiteral("library.db"));
    QVERIFY(path.startsWith(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)));
}

void TestDatabase::openRejectsFileThatIsNotADatabase()
{
    // Негативен сценарий: избран е грешен файл (напр. текстов документ).
    // Програмата трябва да откаже с обяснение и да НЕ промени файла.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("not-a-database.db"));
    const QByteArray content = QByteArray("Това е текст, а не база данни.\n").repeated(40);
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(content);
    }

    QString error;
    QVERIFY(!Database::open(path, &error));
    QVERIFY(!error.isEmpty());

    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), content);
}

QTEST_GUILESS_MAIN(TestDatabase)
#include "tst_database.moc"
