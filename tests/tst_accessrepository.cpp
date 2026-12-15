// Тестове за AccessRepository: кой е библиотекар и кой читател (вход с Google).

#include "accessrepository.h"
#include "database.h"
#include "readerrepository.h"

#include <QtTest>

class TestAccessRepository : public QObject
{
    Q_OBJECT

private slots:
    void init() { QVERIFY(Database::open(QStringLiteral(":memory:"), nullptr)); }
    void cleanup() { Database::close(); }

    void domainEmail_data();
    void domainEmail();
    void firstUserBecomesLibrarian();
    void othersAreReaders();
    void librarianIsCaseInsensitive();
    void readerCardFoundByEmail();
    void anonymizedReaderHasNoCard();
    void addLibrarianValidates();
    void cannotRemoveYourself();
    void removedLibrarianBecomesReader();

private:
    static int addReader(const QString &no, const QString &email);
    const QString D = QStringLiteral("trakia-uni.bg");
};

int TestAccessRepository::addReader(const QString &no, const QString &email)
{
    Reader r;
    r.readerNo = no;
    r.firstName = QStringLiteral("Мария");
    r.lastName = QStringLiteral("Петрова");
    r.email = email;
    QString error;
    if (!ReaderRepository().insert(r, &error))
        qWarning() << error;
    return r.id;
}

void TestAccessRepository::domainEmail_data()
{
    QTest::addColumn<QString>("email");
    QTest::addColumn<bool>("ok");
    QTest::newRow("обикновен") << "ivan.petrov@trakia-uni.bg" << true;
    QTest::newRow("главни букви") << "Ivan@TRAKIA-UNI.BG" << true;
    QTest::newRow("gmail") << "ivan@gmail.com" << false;
    QTest::newRow("поддомейн") << "ivan@evil.trakia-uni.bg" << false;
    QTest::newRow("домейн като префикс") << "ivan@trakia-uni.bg.evil.com" << false;
    QTest::newRow("точката е буквална") << "ivan@trakia-uniXbg" << false;
    QTest::newRow("без локална част") << "@trakia-uni.bg" << false;
    QTest::newRow("две @") << "a@b@trakia-uni.bg" << false;
    QTest::newRow("празен") << "" << false;
}

void TestAccessRepository::domainEmail()
{
    QFETCH(QString, email);
    QFETCH(bool, ok);
    QCOMPARE(AccessRepository::isDomainEmail(email, D), ok);
}

void TestAccessRepository::firstUserBecomesLibrarian()
{
    QString error;
    const auto s = AccessRepository().sessionFor(QStringLiteral("Admin@trakia-uni.bg"), {}, &error);
    QVERIFY2(s, qPrintable(error));
    QVERIFY(s->firstLibrarian);
    QVERIFY(s->isLibrarian());
    QCOMPARE(s->email, QStringLiteral("admin@trakia-uni.bg"));
    QCOMPARE(AccessRepository().librarians(), QStringList{QStringLiteral("admin@trakia-uni.bg")});
}

void TestAccessRepository::othersAreReaders()
{
    AccessRepository repo;
    QVERIFY(repo.sessionFor(QStringLiteral("admin@trakia-uni.bg"), {}, nullptr));
    const auto s = repo.sessionFor(QStringLiteral("student@trakia-uni.bg"), {}, nullptr);
    QVERIFY(s);
    QVERIFY(!s->firstLibrarian);
    QCOMPARE(s->role, UserRole::Reader);
    QCOMPARE(repo.librarians().size(), 1);
}

void TestAccessRepository::librarianIsCaseInsensitive()
{
    AccessRepository repo;
    QVERIFY(repo.sessionFor(QStringLiteral("admin@trakia-uni.bg"), {}, nullptr));
    QVERIFY(repo.sessionFor(QStringLiteral("ADMIN@Trakia-Uni.bg"), {}, nullptr)->isLibrarian());
}

void TestAccessRepository::readerCardFoundByEmail()
{
    const int id = addReader(QStringLiteral("R-1"), QStringLiteral("Maria.Petrova@trakia-uni.bg"));
    addReader(QStringLiteral("R-2"), QStringLiteral("other@trakia-uni.bg"));
    QCOMPARE(AccessRepository().readerIdForEmail(QStringLiteral("maria.petrova@trakia-uni.bg")), id);
    QCOMPARE(AccessRepository().readerIdForEmail(QStringLiteral("nobody@trakia-uni.bg")), 0);
}

void TestAccessRepository::anonymizedReaderHasNoCard()
{
    const int id = addReader(QStringLiteral("R-1"), QStringLiteral("maria@trakia-uni.bg"));
    QString error;
    QVERIFY2(ReaderRepository().anonymize(id, &error), qPrintable(error));
    QCOMPARE(AccessRepository().readerIdForEmail(QStringLiteral("maria@trakia-uni.bg")), 0);
}

void TestAccessRepository::addLibrarianValidates()
{
    AccessRepository repo;
    QString error;
    QVERIFY(!repo.addLibrarian(QStringLiteral("x@gmail.com"), D, &error));
    QVERIFY(error.contains(D));
    QVERIFY2(repo.addLibrarian(QStringLiteral(" New@Trakia-Uni.bg "), D, &error), qPrintable(error));
    QVERIFY(!repo.addLibrarian(QStringLiteral("new@trakia-uni.bg"), D, &error)); // повторен
    QCOMPARE(repo.librarians(), QStringList{QStringLiteral("new@trakia-uni.bg")});
}

void TestAccessRepository::cannotRemoveYourself()
{
    AccessRepository repo;
    QVERIFY(repo.sessionFor(QStringLiteral("admin@trakia-uni.bg"), {}, nullptr));
    QString error;
    QVERIFY(!repo.removeLibrarian(QStringLiteral("admin@trakia-uni.bg"), QStringLiteral("ADMIN@trakia-uni.bg"), &error));
    QVERIFY(repo.isLibrarian(QStringLiteral("admin@trakia-uni.bg")));
}

void TestAccessRepository::removedLibrarianBecomesReader()
{
    AccessRepository repo;
    QVERIFY(repo.sessionFor(QStringLiteral("admin@trakia-uni.bg"), {}, nullptr));
    QString error;
    QVERIFY(repo.addLibrarian(QStringLiteral("second@trakia-uni.bg"), D, &error));
    QVERIFY2(repo.removeLibrarian(QStringLiteral("second@trakia-uni.bg"), QStringLiteral("admin@trakia-uni.bg"), &error),
             qPrintable(error));
    QCOMPARE(repo.sessionFor(QStringLiteral("second@trakia-uni.bg"), {}, nullptr)->role, UserRole::Reader);
    QVERIFY(!repo.removeLibrarian(QStringLiteral("second@trakia-uni.bg"), QStringLiteral("admin@trakia-uni.bg"), &error));
}

QTEST_GUILESS_MAIN(TestAccessRepository)
#include "tst_accessrepository.moc"
