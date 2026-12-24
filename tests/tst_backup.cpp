// Тестове за архивирането (ФИ-11, БП-14). Работят с истински файлове във
// временна папка: тук важното е точно какво остава на диска.

#include "backup.h"
#include "database.h"
#include "filestore.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

class TestBackup : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void automatic_firstStartHasNothingToSave();
    void automatic_copiesTheData();
    void automatic_skipsWhenNothingChanged();
    void automatic_keepsLastSeven();
    void automatic_damagedDatabaseKeepsOldBackups();
    void automatic_doesNotTouchForeignFiles();

    void manual_copiesFilesOnlyOnce();
    void manual_countsMissingFiles();
    void manual_cancelLeavesNoBackup();

    void restore_bringsBackDataAndFiles();
    void restore_makesSafetyBackup();
    void restore_reportsMissingFiles();
    void restore_skipsDamagedFile();
    void restore_signsStudentsOut();
    void restore_upgradesOldBackup();
    void restore_worksWhileServerIsConnected();
    void restore_failsWhileOthersWriteAndKeepsData();
    void restore_rejectsBadFiles();
    void restore_rejectsNewerVersion();
    void restore_brokenReferencesKeepData();

    void recover_prefersAutomaticBackup();
    void recover_replacesDamagedDatabase();
    void recover_badBackupPutsOldFileBack();

private:
    QString path(const QString &name) const { return m_dir->filePath(name); }
    Backup backup() const { return Backup(path("backups"), path("files")); }
    static bool exec(const QString &sql, const QSqlDatabase &db = QSqlDatabase::database());
    // Изпълнява заявка върху друг файл на база (напр. за да развали архив).
    static bool execIn(const QString &file, const QStringList &statements);
    static int number(const QString &sql);
    static void writeFile(const QString &path, const QByteArray &content);
    static QByteArray readFile(const QString &path);
    // Добавя издание с файл в хранилището; връща отпечатъка му.
    QString addEdition(const QString &title);
    QString storedFile(const QString &root, const QString &sha) const
    {
        return FileStore(path(root)).pathFor(sha, "pdf");
    }

    std::unique_ptr<QTemporaryDir> m_dir;
    QString m_db;
    QString m_error;
    const QDateTime m_now{QDate(2026, 12, 22), QTime(15, 30, 5)};
};

void TestBackup::init()
{
    m_dir = std::make_unique<QTemporaryDir>();
    QVERIFY(m_dir->isValid());
    m_db = path("library.db");
    m_error.clear();
    QVERIFY2(Database::open(m_db, &m_error), qPrintable(m_error));
}

void TestBackup::cleanup()
{
    Database::close();
    m_dir.reset();
    // Всяка помощна връзка трябва да е затворена, иначе файлът ѝ остава заключен.
    QCOMPARE(QSqlDatabase::connectionNames(), QStringList());
}

bool TestBackup::exec(const QString &sql, const QSqlDatabase &db)
{
    QSqlQuery q(db);
    const bool ok = q.exec(sql);
    if (!ok)
        qWarning() << q.lastError().text() << sql;
    return ok;
}

bool TestBackup::execIn(const QString &file, const QStringList &statements)
{
    bool ok = false;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "other");
        db.setDatabaseName(file);
        ok = db.open();
        for (const QString &sql : statements)
            ok = ok && exec(sql, db);
        db.close();
    }
    QSqlDatabase::removeDatabase("other");
    return ok;
}

int TestBackup::number(const QString &sql)
{
    QSqlQuery q;
    return q.exec(sql) && q.next() ? q.value(0).toInt() : -1;
}

void TestBackup::writeFile(const QString &path, const QByteArray &content)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(content);
}

QByteArray TestBackup::readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QString TestBackup::addEdition(const QString &title)
{
    const QByteArray content = "%PDF-1.4 " + title.toUtf8();
    const QString sha = QString::fromLatin1(QCryptographicHash::hash(content, QCryptographicHash::Sha256).toHex());
    writeFile(storedFile("files", sha), content);
    QSqlQuery q;
    q.prepare("INSERT INTO e_editions (title, category_id, file_name, format, file_size, sha256)"
              " VALUES (?, 1, 'a.pdf', 'pdf', ?, ?)");
    q.addBindValue(title);
    q.addBindValue(content.size());
    q.addBindValue(sha);
    if (!q.exec())
        qWarning() << q.lastError().text();
    return sha;
}

// --- Автоматичен архив ------------------------------------------------------

void TestBackup::automatic_firstStartHasNothingToSave()
{
    QVERIFY(backup().createAutomatic(path("no-such.db"), &m_error, m_now));
    QVERIFY(backup().list().isEmpty());
}

void TestBackup::automatic_copiesTheData()
{
    addEdition("Под игото");
    QVERIFY2(backup().createAutomatic(m_db, &m_error, m_now), qPrintable(m_error));

    const QList<BackupInfo> all = backup().list();
    QCOMPARE(all.size(), 1);
    QCOMPARE(QFileInfo(all[0].path).fileName(), "auto-2026-12-22_15-30-05.db");
    QCOMPARE(all[0].kind, BackupInfo::Automatic);
    QCOMPARE(all[0].createdAt, m_now);
    QVERIFY(all[0].size > 0);
    const auto summary = Backup::inspect(all[0].path, &m_error);
    QVERIFY2(summary, qPrintable(m_error));
    QCOMPARE(summary->editions, 1);
}

void TestBackup::automatic_skipsWhenNothingChanged()
{
    QVERIFY(backup().createAutomatic(m_db, &m_error, m_now));
    // Затваряне и отваряне (както при ново стартиране), без промени.
    Database::close();
    QVERIFY(Database::open(m_db, &m_error));
    QVERIFY(backup().createAutomatic(m_db, &m_error, m_now.addDays(1)));
    QCOMPARE(backup().list().size(), 1);

    addEdition("Нова книга");
    QVERIFY(backup().createAutomatic(m_db, &m_error, m_now.addDays(2)));
    QCOMPARE(backup().list().size(), 2);
    QCOMPARE(QDir(path("backups")).entryList(QDir::Files).size(), 2); // няма останал .part
}

void TestBackup::automatic_keepsLastSeven()
{
    for (int i = 0; i < 9; ++i) {
        addEdition(QString("Книга %1").arg(i));
        QVERIFY(backup().createAutomatic(m_db, &m_error, m_now.addDays(i)));
    }
    const QList<BackupInfo> all = backup().list();
    QCOMPARE(all.size(), 7);
    QCOMPARE(all.first().createdAt, m_now.addDays(8)); // най-новият е първи
    QCOMPARE(all.last().createdAt, m_now.addDays(2));  // двата най-стари ги няма
}

void TestBackup::automatic_damagedDatabaseKeepsOldBackups()
{
    QVERIFY(backup().createAutomatic(m_db, &m_error, m_now));
    Database::close();
    // Развалена среда на файла: заглавието е наред, данните - не.
    QByteArray bytes = readFile(m_db);
    QVERIFY(bytes.size() > 8192);
    bytes = bytes.left(4096) + QByteArray(bytes.size() - 4096, 'x');
    writeFile(m_db, bytes);

    QVERIFY(!Backup::isHealthy(m_db, nullptr));
    QVERIFY(!backup().createAutomatic(m_db, &m_error, m_now.addDays(1)));
    QVERIFY(!m_error.isEmpty());
    QCOMPARE(backup().list().size(), 1);
    QVERIFY(Backup::inspect(backup().list().first().path, &m_error));
}

void TestBackup::automatic_doesNotTouchForeignFiles()
{
    // Библиотекарят е сложил свои файлове в папката - не се показват и не се трият.
    const QStringList foreign{"auto-old.db", "library-2020-01-01_10-00-00.db", "auto-2020-01-01_10-00-00.db.txt"};
    for (const QString &name : foreign)
        writeFile(path("backups/" + name), "x");
    for (int i = 0; i < 8; ++i) {
        addEdition(QString("Книга %1").arg(i));
        QVERIFY(backup().createAutomatic(m_db, &m_error, m_now.addDays(i)));
    }
    QCOMPARE(backup().list().size(), 7);
    for (const QString &name : foreign)
        QVERIFY2(QFileInfo::exists(path("backups/" + name)), qPrintable(name));
}

// --- Ръчен архив ------------------------------------------------------------

void TestBackup::manual_copiesFilesOnlyOnce()
{
    const QString sha = addEdition("Под игото");
    const auto first = backup().createManual(path("usb"), true, &m_error, {}, m_now);
    QVERIFY2(first, qPrintable(m_error));
    QCOMPARE(QFileInfo(first->path).fileName(), "library-2026-12-22_15-30-05.db");
    QCOMPARE(first->filesCopied, 1);
    QVERIFY(QFileInfo::exists(storedFile("usb/files", sha)));

    // Вторият архив в същата папка (и в същата секунда) копира само новото.
    addEdition("Бай Ганьо");
    const auto second = backup().createManual(path("usb"), true, &m_error, {}, m_now);
    QVERIFY2(second, qPrintable(m_error));
    QVERIFY(second->path != first->path);
    QCOMPARE(second->filesCopied, 1);

    QVERIFY(backup().createManual(path("other"), false, &m_error, {}, m_now));
    QVERIFY(!QFileInfo::exists(path("other/files")));
}

void TestBackup::manual_countsMissingFiles()
{
    const QString sha = addEdition("Изгубена");
    addEdition("Налична");
    QVERIFY(QFile::remove(storedFile("files", sha)));
    const auto result = backup().createManual(path("usb"), true, &m_error, {}, m_now);
    QVERIFY2(result, qPrintable(m_error));
    QCOMPARE(result->filesCopied, 1);
    QCOMPARE(result->filesMissing, 1);
}

void TestBackup::manual_cancelLeavesNoBackup()
{
    addEdition("Едно");
    addEdition("Две");
    const auto result = backup().createManual(path("usb"), true, &m_error,
                                              [](int done, int) { return done < 1; }, m_now);
    QVERIFY(!result);
    // Копираните книги може да останат, но не и .db - той би изглеждал като пълен архив.
    QVERIFY(QDir(path("usb")).entryList(QDir::Files).isEmpty());
}

// --- Възстановяване ---------------------------------------------------------

void TestBackup::restore_bringsBackDataAndFiles()
{
    const QString sha = addEdition("Под игото");
    QVERIFY(exec("INSERT INTO students (email, name) VALUES ('a@trakia-uni.bg', 'Мария')"));
    QVERIFY(exec("INSERT INTO reading_sessions (edition_id, started_at, minutes)"
                 " VALUES (1, '2026-12-01T10:00:00', 30)"));
    const auto saved = backup().createManual(path("usb"), true, &m_error, {}, m_now);
    QVERIFY(saved);

    // Всичко се "загубва", а се появяват други данни.
    QVERIFY(exec("DELETE FROM students"));
    QVERIFY(exec("DELETE FROM e_editions"));
    QVERIFY(exec("DELETE FROM categories"));
    QVERIFY(exec("INSERT INTO categories (name) VALUES ('Грешна')"));
    QVERIFY(QFile::remove(storedFile("files", sha)));

    const auto result = backup().restore(saved->path, &m_error, {}, m_now);
    QVERIFY2(result, qPrintable(m_error));
    QCOMPARE(result->filesCopied, 1);
    QCOMPARE(result->filesMissing, 0);
    QCOMPARE(number("SELECT COUNT(*) FROM e_editions WHERE title = 'Под игото' AND category_id = 1"), 1);
    QCOMPARE(number("SELECT COUNT(*) FROM students"), 1);
    QCOMPARE(number("SELECT minutes FROM reading_sessions"), 30);
    QCOMPARE(number("SELECT COUNT(*) FROM categories WHERE name = 'Грешна'"), 0);
    QCOMPARE(FileStore::sha256Of(storedFile("files", sha)), sha);
    // След възстановяването защитите пак са включени, а архивът е откачен.
    QCOMPARE(number("PRAGMA foreign_keys"), 1);
    QCOMPARE(number("SELECT COUNT(*) FROM pragma_database_list WHERE name = 'restored'"), 0);
}

void TestBackup::restore_makesSafetyBackup()
{
    const auto saved = backup().createManual(path("usb"), false, &m_error, {}, m_now);
    QVERIFY(saved);
    addEdition("Добавена след архива");

    const auto result = backup().restore(saved->path, &m_error, {}, m_now);
    QVERIFY2(result, qPrintable(m_error));
    QCOMPARE(number("SELECT COUNT(*) FROM e_editions"), 0);

    // Грешен избор: връщаме се към данните отпреди възстановяването.
    QCOMPARE(backup().list().size(), 1);
    QCOMPARE(backup().list().first().kind, BackupInfo::BeforeRestore);
    QCOMPARE(backup().list().first().path, result->safetyBackupPath);
    QVERIFY2(backup().restore(result->safetyBackupPath, &m_error, {}, m_now), qPrintable(m_error));
    QCOMPARE(number("SELECT COUNT(*) FROM e_editions"), 1);
}

void TestBackup::restore_reportsMissingFiles()
{
    const QString sha = addEdition("Книга");
    const auto saved = backup().createManual(path("usb"), /*includeFiles=*/false, &m_error, {}, m_now);
    QVERIFY(saved);
    QVERIFY(QFile::remove(storedFile("files", sha)));
    const auto result = backup().restore(saved->path, &m_error, {}, m_now);
    QVERIFY2(result, qPrintable(m_error));
    QCOMPARE(result->filesMissing, 1);
}

void TestBackup::restore_skipsDamagedFile()
{
    const QString sha = addEdition("Книга");
    const auto saved = backup().createManual(path("usb"), true, &m_error, {}, m_now);
    QVERIFY(saved);
    QVERIFY(QFile::remove(storedFile("files", sha)));
    writeFile(storedFile("usb/files", sha), "повреден файл");

    const auto result = backup().restore(saved->path, &m_error, {}, m_now);
    QVERIFY2(result, qPrintable(m_error));
    QCOMPARE(result->filesCopied, 0);
    QCOMPARE(result->filesMissing, 1);
    QVERIFY(!QFileInfo::exists(storedFile("files", sha)));
}

void TestBackup::restore_signsStudentsOut()
{
    const QString session = "INSERT INTO api_sessions (token_hash, email, role, expires_at)"
                            " VALUES ('%1', 'a@trakia-uni.bg', 'student', '2027-01-01')";
    QVERIFY(exec(session.arg(QString(64, 'a'))));
    const auto saved = backup().createManual(path("usb"), false, &m_error, {}, m_now);
    QVERIFY(saved);
    QVERIFY(exec(session.arg(QString(64, 'b'))));
    QVERIFY2(backup().restore(saved->path, &m_error, {}, m_now), qPrintable(m_error));
    QCOMPARE(number("SELECT COUNT(*) FROM api_sessions"), 0);
}

void TestBackup::restore_upgradesOldBackup()
{
    // Архив от първата версия: само четирите таблици, без новите колони.
    const QString old = path("old.db");
    QVERIFY(execIn(old, {
        "CREATE TABLE categories (id INTEGER PRIMARY KEY, name TEXT NOT NULL UNIQUE)",
        "CREATE TABLE materials (id INTEGER PRIMARY KEY, inventory_no TEXT NOT NULL UNIQUE,"
        " type TEXT NOT NULL, title TEXT NOT NULL, author TEXT, category_id INTEGER, year INTEGER, location TEXT)",
        "CREATE TABLE readers (id INTEGER PRIMARY KEY, reader_no TEXT NOT NULL UNIQUE, first_name TEXT NOT NULL,"
        " last_name TEXT NOT NULL, phone TEXT, email TEXT, registered_on TEXT NOT NULL DEFAULT (date('now')))",
        "CREATE TABLE loans (id INTEGER PRIMARY KEY, material_id INTEGER NOT NULL, reader_id INTEGER NOT NULL,"
        " loan_date TEXT NOT NULL, due_date TEXT NOT NULL, return_date TEXT)",
        "INSERT INTO categories VALUES (5, 'Стара категория')",
        "INSERT INTO materials VALUES (1, 'INV-1', 'book', 'Стара книга', NULL, 5, 1950, 'А-1')"}));
    const QByteArray before = readFile(old);

    QVERIFY2(backup().restore(old, &m_error, {}, m_now), qPrintable(m_error));
    QCOMPARE(number("SELECT COUNT(*) FROM materials WHERE title = 'Стара книга' AND status = 'active'"
                    " AND location = 'А-1' AND category_id = 5"), 1);
    QCOMPARE(number("SELECT COUNT(*) FROM categories"), 1);
    // Таблиците, които архивът няма, са с началните си данни.
    QVERIFY(number("SELECT COUNT(*) FROM student_fields") > 0);
    // Самият архив не е променен.
    QCOMPARE(readFile(old), before);
}

void TestBackup::restore_worksWhileServerIsConnected()
{
    const auto saved = backup().createManual(path("usb"), false, &m_error, {}, m_now);
    QVERIFY(saved);
    addEdition("Нова");
    {
        // Сървърът: втора връзка към СЪЩИЯ файл, отворена през цялото време.
        QSqlDatabase server = QSqlDatabase::addDatabase("QSQLITE", "server");
        server.setDatabaseName(m_db);
        QVERIFY(server.open());
        auto count = [&server] {
            QSqlQuery q("SELECT COUNT(*) FROM e_editions", server);
            return q.next() ? q.value(0).toInt() : -1;
        };
        QCOMPARE(count(), 1);
        QVERIFY2(backup().restore(saved->path, &m_error, {}, m_now), qPrintable(m_error));
        QCOMPARE(count(), 0); // вижда новите данни веднага, без рестарт
        server.close();
    }
    QSqlDatabase::removeDatabase("server");
}

void TestBackup::restore_failsWhileOthersWriteAndKeepsData()
{
    const auto saved = backup().createManual(path("usb"), false, &m_error, {}, m_now);
    QVERIFY(saved);
    addEdition("Остава");
    QVERIFY(exec("PRAGMA busy_timeout = 50")); // да не чакаме 5 секунди в теста
    {
        QSqlDatabase server = QSqlDatabase::addDatabase("QSQLITE", "server");
        server.setDatabaseName(m_db);
        QVERIFY(server.open());
        QVERIFY(exec("BEGIN IMMEDIATE", server)); // сървърът записва нещо
        QVERIFY(!backup().restore(saved->path, &m_error, {}, m_now));
        QVERIFY(!m_error.isEmpty());
        QVERIFY(exec("ROLLBACK", server));
        server.close();
    }
    QSqlDatabase::removeDatabase("server");
    QCOMPARE(number("SELECT COUNT(*) FROM e_editions"), 1);
    QCOMPARE(number("PRAGMA foreign_keys"), 1);
    // Вторият опит минава.
    QVERIFY2(backup().restore(saved->path, &m_error, {}, m_now), qPrintable(m_error));
    QCOMPARE(number("SELECT COUNT(*) FROM e_editions"), 0);
}

void TestBackup::restore_rejectsBadFiles()
{
    addEdition("Остава");
    writeFile(path("text.db"), QByteArray("Това е текст, а не база данни.\n").repeated(40));
    QVERIFY(execIn(path("other.db"), {"CREATE TABLE recipes (id INTEGER)"}));

    // Текст, чужда база, липсващ файл, самата база на програмата.
    for (const QString &bad : {path("text.db"), path("other.db"), path("none.db"), m_db}) {
        m_error.clear();
        QVERIFY2(!backup().restore(bad, &m_error, {}, m_now), qPrintable(bad));
        QVERIFY2(!m_error.isEmpty(), qPrintable(bad));
    }
    QCOMPARE(number("SELECT COUNT(*) FROM e_editions"), 1);
    QVERIFY(backup().list().isEmpty()); // отказано е, преди да се пипне каквото и да е
}

void TestBackup::restore_rejectsNewerVersion()
{
    auto saved = backup().createManual(path("usb"), false, &m_error, {}, m_now);
    QVERIFY(saved);
    QVERIFY(execIn(saved->path, {QString("PRAGMA user_version = %1").arg(Database::DataVersion + 1)}));
    QVERIFY(!backup().restore(saved->path, &m_error, {}, m_now));
    QVERIFY2(m_error.contains("по-нова версия"), qPrintable(m_error));

    // Непозната колона: по-добре отказ, отколкото мълчалива загуба.
    saved = backup().createManual(path("usb"), false, &m_error, {}, m_now);
    QVERIFY(saved);
    QVERIFY(execIn(saved->path, {"ALTER TABLE e_editions ADD COLUMN rating INTEGER"}));
    m_error.clear();
    QVERIFY(!backup().restore(saved->path, &m_error, {}, m_now));
    QVERIFY2(m_error.contains("по-нова версия"), qPrintable(m_error));
}

void TestBackup::restore_brokenReferencesKeepData()
{
    // Архив със запис към несъществуваща категория. Познава се чак в края на
    // транзакцията, когато таблиците вече са сменени - ROLLBACK трябва да
    // върне всичко.
    addEdition("Остава");
    const auto saved = backup().createManual(path("usb"), false, &m_error, {}, m_now);
    QVERIFY(saved);
    QVERIFY(execIn(saved->path, {"PRAGMA foreign_keys = OFF", "UPDATE e_editions SET category_id = 999"}));

    const int categories = number("SELECT COUNT(*) FROM categories");
    QVERIFY(!backup().restore(saved->path, &m_error, {}, m_now));
    QVERIFY2(m_error.contains("e_editions"), qPrintable(m_error));
    QCOMPARE(number("SELECT category_id FROM e_editions"), 1);
    QCOMPARE(number("SELECT COUNT(*) FROM categories"), categories);
    QCOMPARE(number("PRAGMA foreign_keys"), 1);
}

// --- Повредена база ---------------------------------------------------------

void TestBackup::recover_prefersAutomaticBackup()
{
    QVERIFY(!backup().bestForRecovery());
    // Само "преди възстановяване" - по-добре то, отколкото нищо.
    const auto saved = backup().createManual(path("usb"), false, &m_error, {}, m_now);
    QVERIFY(backup().restore(saved->path, &m_error, {}, m_now.addDays(5)));
    QCOMPARE(backup().bestForRecovery()->kind, BackupInfo::BeforeRestore);

    // Автоматичният е с предимство, макар да е по-стар.
    QVERIFY(backup().createAutomatic(m_db, &m_error, m_now));
    QCOMPARE(backup().bestForRecovery()->kind, BackupInfo::Automatic);

    // Най-новият автоматичен е повреден -> предишният.
    writeFile(path("backups/auto-2026-12-30_10-00-00.db"), "повреден");
    QCOMPARE(backup().bestForRecovery()->createdAt, m_now);
}

void TestBackup::recover_replacesDamagedDatabase()
{
    addEdition("Спасена");
    QVERIFY(backup().createAutomatic(m_db, &m_error, m_now));
    Database::close();
    const QByteArray garbage = QByteArray("повредено ").repeated(1000);
    writeFile(m_db, garbage);
    QVERIFY(!Database::open(m_db, &m_error));

    const auto result = backup().recover(m_db, backup().list().first().path, &m_error, m_now);
    QVERIFY2(result, qPrintable(m_error));
    QCOMPARE(number("SELECT COUNT(*) FROM e_editions WHERE title = 'Спасена'"), 1);
    QCOMPARE(result->filesMissing, 0);
    // Повреденият файл е запазен - може някой да извади още нещо от него.
    QCOMPARE(QFileInfo(result->safetyBackupPath).fileName(), "library-damaged-2026-12-22_15-30-05.db");
    QCOMPARE(readFile(result->safetyBackupPath), garbage);
}

void TestBackup::recover_badBackupPutsOldFileBack()
{
    Database::close();
    const QByteArray garbage = QByteArray("повредено ").repeated(1000);
    writeFile(m_db, garbage);
    writeFile(path("bad.db"), "и архивът е повреден");
    QVERIFY(!backup().recover(m_db, path("bad.db"), &m_error, m_now));
    QVERIFY(!m_error.isEmpty());
    QCOMPARE(readFile(m_db), garbage);
}

QTEST_GUILESS_MAIN(TestBackup)
#include "tst_backup.moc"
