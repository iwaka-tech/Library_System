// Тестове за класа Database и за правилата, заложени в схемата.
// Всеки тест работи с нова празна база в паметта (":memory:"), така че
// тестовете не зависят един от друг и не пипат истинската база.

#include "database.h"

#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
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
    void newFacultyIsAddedOnlyOnce();
    void readingSessionsBecomeAnonymous();
    void oldInquiriesGetLastingNumbers();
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
    // sqlite_sequence я прави самата SQLite - там помни докъде е AUTOINCREMENT.
    QSqlQuery query(QStringLiteral("SELECT name FROM sqlite_master WHERE type = 'table'"
                                   " AND name <> 'sqlite_sequence'"));
    QSet<QString> tables;
    while (query.next())
        tables.insert(query.value(0).toString());

    const QSet<QString> expected{"categories", "materials", "readers", "loans", "librarians", "e_resources", "e_editions", "edition_summaries", "edition_summary_sources", "student_fields", "students", "student_values", "reading_sessions", "reading_session_groups", "reading_progress", "bookmarks", "notes", "note_quotes", "inquiries", "inquiry_messages", "api_sessions"};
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

// Еднократна промяна по данните (PRAGMA user_version): старата база
// получава новия факултет, но ако библиотекарят го махне, той не се връща.
void TestDatabase::newFacultyIsAddedOnlyOnce()
{
    Database::close(); // init() е отворил база в паметта
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("faculty.db"));
    const QString faculty = QStringLiteral("Факултет „Дигитални и зелени технологии“");
    auto options = [] {
        QSqlQuery q(QStringLiteral("SELECT options FROM student_fields WHERE label = 'Факултет'"));
        return q.next() ? q.value(0).toString().split(QLatin1Char('\n')) : QStringList();
    };
    auto removeFaculty = [&](int version) {
        QStringList list = options();
        list.removeAll(faculty);
        QSqlQuery q;
        q.prepare(QStringLiteral("UPDATE student_fields SET options = ? WHERE label = 'Факултет'"));
        q.addBindValue(list.join(QLatin1Char('\n')));
        QVERIFY(q.exec());
        QVERIFY(q.exec(QStringLiteral("PRAGMA user_version = %1").arg(version)));
    };
    QString error;

    // Нова база: факултетът е от началните данни, точно веднъж.
    QVERIFY2(Database::open(path, &error), qPrintable(error));
    QCOMPARE(options().count(faculty), 1);

    // "Стара" база (версия 0, без факултета) -> добавя се.
    removeFaculty(0);
    Database::close();
    QVERIFY2(Database::open(path, &error), qPrintable(error));
    QCOMPARE(options().count(faculty), 1);
    QCOMPARE(options().last(), faculty);

    // Библиотекарят го маха (версията вече е 1) -> не се връща.
    removeFaculty(1);
    Database::close();
    QVERIFY2(Database::open(path, &error), qPrintable(error));
    QCOMPARE(options().count(faculty), 0);
    Database::close();
}

// Промяна 2: старите сесии четене губят имейла на студента, но остават
// в статистиката заедно с групата му.
void TestDatabase::readingSessionsBecomeAnonymous()
{
    Database::close();
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("named.db"));
    QString error;
    QVERIFY2(Database::open(path, &error), qPrintable(error));
    // Връщаме таблицата във вида ѝ от версия 1 и записваме две сесии.
    for (const char *sql : {
             "DROP TABLE reading_session_groups",
             "DROP TABLE reading_sessions",
             "CREATE TABLE reading_sessions (id INTEGER PRIMARY KEY,"
             " student_email TEXT NOT NULL REFERENCES students(email) ON DELETE CASCADE,"
             " edition_id INTEGER NOT NULL REFERENCES e_editions(id) ON DELETE CASCADE,"
             " started_at TEXT NOT NULL, minutes INTEGER NOT NULL DEFAULT 0, client_id TEXT)",
             "INSERT INTO e_editions (id, title, file_name, format, file_size, sha256)"
             " VALUES (1, 'Химия', 'f.pdf', 'pdf', 10, printf('%064d', 1))",
             "INSERT INTO students (email) VALUES ('maria@trakia-uni.bg'), ('ivan@trakia-uni.bg')",
             "INSERT INTO student_values SELECT 'maria@trakia-uni.bg', id, '2' FROM student_fields WHERE label = 'Курс'",
             "INSERT INTO student_values SELECT 'maria@trakia-uni.bg', id, '2101' FROM student_fields"
             " WHERE label = 'Факултетен номер'",
             "INSERT INTO reading_sessions VALUES (7, 'maria@trakia-uni.bg', 1, '2026-12-01T10:47:12', 30, 'abc')",
             "INSERT INTO reading_sessions VALUES (8, 'ivan@trakia-uni.bg', 1, '2026-12-02T09:00:00', 5, NULL)",
             "PRAGMA user_version = 1"}) {
        QSqlQuery q;
        QVERIFY2(q.exec(QString::fromUtf8(sql)), qPrintable(q.lastError().text()));
    }
    Database::close();

    for (int i = 0; i < 2; ++i) { // второто отваряне не променя нищо
        QVERIFY2(Database::open(path, &error), qPrintable(error));
        {
            QSqlQuery q(QStringLiteral("SELECT * FROM reading_sessions ORDER BY id"));
            QCOMPARE(q.record().indexOf(QStringLiteral("student_email")), -1);
            QVERIFY(q.next());
            QCOMPARE(q.value(QStringLiteral("id")).toInt(), 7);
            QCOMPARE(q.value(QStringLiteral("started_at")).toString(), QStringLiteral("2026-12-01T10:00:00"));
            QCOMPARE(q.value(QStringLiteral("minutes")).toInt(), 30);
            QCOMPARE(q.value(QStringLiteral("client_id")).toString(), QStringLiteral("abc"));
            QVERIFY(q.next());
            QVERIFY(!q.next());
            // Преписан е курсът, но не и факултетният номер - той сочи към човек.
            QSqlQuery groups(QStringLiteral("SELECT g.session_id, f.label, g.value FROM reading_session_groups g"
                                            " JOIN student_fields f ON f.id = g.field_id"));
            QVERIFY(groups.next());
            QCOMPARE(groups.value(0).toInt(), 7);
            QCOMPARE(groups.value(1).toString(), QStringLiteral("Курс"));
            QCOMPARE(groups.value(2).toString(), QStringLiteral("2"));
            QVERIFY(!groups.next());
        }
        Database::close();
    }
}

// Промяна 3: въпросите от „Питай библиотеката“ се преместват в нова таблица,
// която не дава номера на изтрит въпрос на следващия. Нищо не се губи.
void TestDatabase::oldInquiriesGetLastingNumbers()
{
    Database::close();
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("inquiries.db"));
    QString error;
    QVERIFY2(Database::open(path, &error), qPrintable(error));
    // Таблицата от версия 2, с един въпрос с име и един анонимен.
    for (const char *sql : {
             "DROP TABLE inquiries",
             "CREATE TABLE inquiries (id INTEGER PRIMARY KEY,"
             " student_email TEXT REFERENCES students(email) ON DELETE CASCADE,"
             " key_hash TEXT UNIQUE CHECK (length(key_hash) = 64), about TEXT CHECK (length(about) <= 300),"
             " answered_to INTEGER NOT NULL DEFAULT 0, seen_to INTEGER NOT NULL DEFAULT 0,"
             " CHECK ((student_email IS NULL) <> (key_hash IS NULL)))",
             "CREATE INDEX idx_inquiries_student ON inquiries(student_email)",
             "INSERT INTO students (email) VALUES ('ivan@trakia-uni.bg')",
             "INSERT INTO inquiries VALUES (4, 'ivan@trakia-uni.bg', NULL, 'Химия', 11, 10)",
             "INSERT INTO inquiries VALUES (7, NULL, printf('%064d', 1), NULL, 0, 0)",
             "INSERT INTO inquiry_messages VALUES (10, 4, 'student', 'Въпрос', '2026-12-24')",
             "INSERT INTO inquiry_messages VALUES (11, 4, 'library', 'Отговор', '2026-12-24')",
             "INSERT INTO inquiry_messages VALUES (12, 7, 'student', 'Анонимен', '2026-12-24')",
             "PRAGMA user_version = 2"}) {
        QSqlQuery q;
        QVERIFY2(q.exec(QString::fromUtf8(sql)), qPrintable(q.lastError().text()));
    }
    const auto rows = [](const QString &sql) {
        QStringList list;
        QSqlQuery q(sql);
        while (q.next()) {
            QStringList row;
            for (int i = 0; i < q.record().count(); ++i)
                row << q.value(i).toString();
            list << row.join(QLatin1Char('|'));
        }
        return list;
    };
    const QString inquiries = QStringLiteral("SELECT * FROM inquiries ORDER BY id");
    const QString messages = QStringLiteral("SELECT * FROM inquiry_messages ORDER BY id");
    const QStringList inquiriesBefore = rows(inquiries);
    const QStringList messagesBefore = rows(messages);
    QCOMPARE(inquiriesBefore.size(), 2);
    QCOMPARE(messagesBefore.size(), 3);

    for (int i = 0; i < 2; ++i) { // второто отваряне не променя нищо
        Database::close();
        QVERIFY2(Database::open(path, &error), qPrintable(error));
        QCOMPARE(rows(inquiries), inquiriesBefore);
        QCOMPARE(rows(messages), messagesBefore);
    }

    QSqlQuery q;
    QVERIFY(q.exec(QStringLiteral("DELETE FROM inquiries WHERE id = 7")));
    QCOMPARE(rows(messages).size(), 2); // връзката между таблиците работи и след преместването
    QVERIFY(q.exec(QStringLiteral("INSERT INTO inquiries (key_hash) VALUES (printf('%064d', 2))")));
    QCOMPARE(q.lastInsertId().toInt(), 8); // а не отново 7
    q.finish();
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
