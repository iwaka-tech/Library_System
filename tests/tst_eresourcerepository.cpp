// Тестове за EResourceRepository: таб "Бази данни".

#include "database.h"
#include "eresourcerepository.h"

#include <QTemporaryDir>
#include <QtTest>

class TestEResourceRepository : public QObject
{
    Q_OBJECT

private slots:
    void init() { QVERIFY(Database::open(QStringLiteral(":memory:"), nullptr)); }
    void cleanup() { Database::close(); }

    void seedHasThreeDatabases();
    void validate_data();
    void validate();
    void insertAndDuplicate();
    void updateAndRemove();
    void unknownIdIsRejected();
    void deletedSeedDoesNotComeBack();
};

void TestEResourceRepository::seedHasThreeDatabases()
{
    const QList<EResource> all = EResourceRepository().all();
    QCOMPARE(all.size(), 3);
    QStringList names;
    for (const EResource &r : all) {
        names << r.name;
        QVERIFY(r.url.startsWith(QStringLiteral("https://")));
        QVERIFY(!r.description.isEmpty());
        QVERIFY(EResourceRepository::validate(r, nullptr));
    }
    QCOMPARE(names, (QStringList{"ProQuest Central Premium", "Scopus", "Web of Science"}));
    QVERIFY(all.last().description.contains(QStringLiteral("MEDLINE")));
}

void TestEResourceRepository::validate_data()
{
    QTest::addColumn<QString>("name");
    QTest::addColumn<QString>("url");
    QTest::addColumn<bool>("ok");
    QTest::newRow("https") << "Scopus" << "https://www.scopus.com/search" << true;
    QTest::newRow("без име") << "  " << "https://www.scopus.com" << false;
    QTest::newRow("http") << "X" << "http://example.com" << false;
    QTest::newRow("файл") << "X" << "file:///C:/Windows/System32/calc.exe" << false;
    QTest::newRow("javascript") << "X" << "javascript:alert(1)" << false;
    QTest::newRow("без адрес") << "X" << "" << false;
    QTest::newRow("без хост") << "X" << "https://" << false;
    QTest::newRow("интервал") << "X" << "https://exa mple.com" << false;
}

void TestEResourceRepository::validate()
{
    QFETCH(QString, name);
    QFETCH(QString, url);
    QFETCH(bool, ok);
    QString error;
    QCOMPARE(EResourceRepository::validate({0, name, url, {}}, &error), ok);
    QCOMPARE(error.isEmpty(), ok);
}

void TestEResourceRepository::insertAndDuplicate()
{
    EResourceRepository repo;
    EResource r{0, QStringLiteral("  Springer  Link "), QStringLiteral("https://link.springer.com"), {}};
    QString error;
    QVERIFY2(repo.insert(r, &error), qPrintable(error));
    QVERIFY(r.id > 0);
    QCOMPARE(r.name, QStringLiteral("Springer Link"));
    EResource same{0, QStringLiteral("scopus"), QStringLiteral("https://x.org"), {}};
    QVERIFY(!repo.insert(same, &error));
    QVERIFY(error.contains(QStringLiteral("scopus")));
    QCOMPARE(repo.all().size(), 4);
}

void TestEResourceRepository::updateAndRemove()
{
    EResourceRepository repo;
    EResource r = repo.all().first();
    r.description = QStringLiteral("Ново описание");
    QString error;
    QVERIFY2(repo.update(r, &error), qPrintable(error));
    QCOMPARE(repo.all().first().description, QStringLiteral("Ново описание"));
    r.url = QStringLiteral("http://insecure.example");
    QVERIFY(!repo.update(r, &error));
    QVERIFY2(repo.remove(r.id, &error), qPrintable(error));
    QCOMPARE(repo.all().size(), 2);
}

void TestEResourceRepository::unknownIdIsRejected()
{
    QString error;
    QVERIFY(!EResourceRepository().update({999, QStringLiteral("X"), QStringLiteral("https://x.org"), {}}, &error));
    QVERIFY(error.contains(QStringLiteral("не съществува")));
    QVERIFY(!EResourceRepository().remove(999, &error));
}

void TestEResourceRepository::deletedSeedDoesNotComeBack()
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("library.db"));
    QVERIFY(Database::open(path, nullptr));
    QVERIFY(EResourceRepository().remove(EResourceRepository().all().first().id, nullptr));
    QVERIFY(Database::open(path, nullptr)); // "рестарт"
    const int count = int(EResourceRepository().all().size());
    Database::close();
    QCOMPARE(count, 2);
}

QTEST_GUILESS_MAIN(TestEResourceRepository)
#include "tst_eresourcerepository.moc"
