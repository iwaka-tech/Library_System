// Тестове за ReaderRepository: проверка на данните, запис, изтриване,
// анонимизиране (ФИ-13, БП-13) и търсене.

#include "database.h"
#include "readerrepository.h"

#include <QSqlQuery>
#include <QtTest>

class TestReaderRepository : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    // --- validate() ---
    void validate_acceptsValidReader();
    void validate_requiredFields_data();
    void validate_requiredFields();
    void validate_phone_data();
    void validate_phone();
    void validate_email_data();
    void validate_email();
    void validate_rejectsFutureRegistration();
    void validate_rejectsReservedAnonPrefix();

    // --- запис ---
    void insertAssignsIdAndDate();
    void insertRejectsDuplicateReaderNo();
    void suggestReaderNoIsFree();
    void updateChangesFields();
    void removeWithoutLoans();
    void removeWithLoansIsRejected();

    // --- анонимизиране ---
    void anonymizeClearsPersonalDataAndKeepsLoans();
    void anonymizeWithActiveLoanIsRejected();
    void anonymizedReaderCannotBeEdited();
    void anonymizeTwiceIsRejected();

    // --- търсене ---
    void searchIsCaseInsensitive();
    void searchHidesAnonymizedByDefault();
    void searchCountsActiveAndOverdueLoans();

    // --- намиране, подреждане и негативни сценарии ---
    void findByReaderNoTrimsInput();
    void findByReaderNoUnknownIsEmpty();
    void searchByPhone();
    void searchSortsByLastThenFirstName();
    void updateRejectsDuplicateReaderNo();
    void updateUnknownIdIsRejected();
    void anonymizeUnknownIdIsRejected();
    void damagedDatabaseGivesErrorNotCrash();

private:
    static Reader validReader();
    int insertOrFail(Reader r);
    void addLoan(int readerId, const QString &dueDate, const QString &returnDate = QString());

    ReaderRepository m_repo;
    int m_nextMaterial = 1;
};

// ---------------------------------------------------------------------

Reader TestReaderRepository::validReader()
{
    Reader r;
    r.readerNo = QStringLiteral("R-00001");
    r.firstName = QStringLiteral("Мария");
    r.lastName = QStringLiteral("Петрова");
    r.phone = QStringLiteral("+359 888 123 456");
    r.email = QStringLiteral("maria@example.com");
    return r;
}

int TestReaderRepository::insertOrFail(Reader r)
{
    QString error;
    if (!m_repo.insert(r, &error))
        qWarning() << "insert failed:" << error;
    return r.id;
}

// Създава нов материал и заемане за читателя.
// returnDate празен = невърнат.
void TestReaderRepository::addLoan(int readerId, const QString &dueDate, const QString &returnDate)
{
    const int materialId = m_nextMaterial++;
    QSqlQuery query;
    query.prepare(QStringLiteral("INSERT INTO materials (id, inventory_no, type, title) VALUES (?, ?, 'book', 'Книга')"));
    query.addBindValue(materialId);
    query.addBindValue(QStringLiteral("INV-%1").arg(materialId));
    QVERIFY(query.exec());

    query.prepare(QStringLiteral(
        "INSERT INTO loans (material_id, reader_id, loan_date, due_date, return_date) VALUES (?, ?, '2020-01-01', ?, ?)"));
    query.addBindValue(materialId);
    query.addBindValue(readerId);
    query.addBindValue(dueDate);
    query.addBindValue(returnDate.isEmpty() ? QVariant() : QVariant(returnDate));
    QVERIFY(query.exec());
}

void TestReaderRepository::init()
{
    m_nextMaterial = 1;
    QString error;
    QVERIFY2(Database::open(QStringLiteral(":memory:"), &error), qPrintable(error));
}

void TestReaderRepository::cleanup()
{
    Database::close();
}

// --- validate() ------------------------------------------------------

void TestReaderRepository::validate_acceptsValidReader()
{
    QString error;
    QVERIFY2(ReaderRepository::validate(validReader(), &error), qPrintable(error));
}

void TestReaderRepository::validate_requiredFields_data()
{
    QTest::addColumn<QString>("field");
    QTest::newRow("читателски номер") << "readerNo";
    QTest::newRow("име") << "firstName";
    QTest::newRow("фамилия") << "lastName";
}

void TestReaderRepository::validate_requiredFields()
{
    QFETCH(QString, field);
    Reader r = validReader();
    const QString blank = QStringLiteral("   ");
    if (field == QLatin1String("readerNo"))
        r.readerNo = blank;
    else if (field == QLatin1String("firstName"))
        r.firstName = blank;
    else
        r.lastName = blank;

    QString error;
    QVERIFY(!ReaderRepository::validate(r, &error));
    QVERIFY(!error.isEmpty());
}

void TestReaderRepository::validate_phone_data()
{
    QTest::addColumn<QString>("phone");
    QTest::addColumn<bool>("expected");
    QTest::newRow("празен (по желание)") << ""                 << true;
    QTest::newRow("мобилен")             << "0888123456"       << true;
    QTest::newRow("с код и интервали")   << "+359 888 123 456" << true;
    QTest::newRow("стационарен с /")     << "02/123 456"       << true;
    QTest::newRow("със скоби")           << "(02) 987 65 43"   << true;
    QTest::newRow("букви")               << "08881234ab"       << false;
    QTest::newRow("имейл вместо телефон")<< "ivan@abv.bg"      << false;
    QTest::newRow("твърде къс")          << "12345"            << false;
    QTest::newRow("плюс не в началото")  << "0888+123456"      << false;
}

void TestReaderRepository::validate_phone()
{
    QFETCH(QString, phone);
    QFETCH(bool, expected);
    Reader r = validReader();
    r.phone = phone;
    QString error;
    QCOMPARE(ReaderRepository::validate(r, &error), expected);
}

void TestReaderRepository::validate_email_data()
{
    QTest::addColumn<QString>("email");
    QTest::addColumn<bool>("expected");
    QTest::newRow("празен (по желание)") << ""                  << true;
    QTest::newRow("обикновен")           << "ivan@abv.bg"       << true;
    QTest::newRow("с поддомейн")         << "a.b@mail.uni.bg"   << true;
    QTest::newRow("без @")               << "ivan.abv.bg"       << false;
    QTest::newRow("без домейн")          << "ivan@"             << false;
    QTest::newRow("без точка в домейна") << "ivan@abv"          << false;
    QTest::newRow("с интервал")          << "iv an@abv.bg"      << false;
    QTest::newRow("две @")               << "ivan@@abv.bg"      << false;
}

void TestReaderRepository::validate_email()
{
    QFETCH(QString, email);
    QFETCH(bool, expected);
    Reader r = validReader();
    r.email = email;
    QString error;
    QCOMPARE(ReaderRepository::validate(r, &error), expected);
}

void TestReaderRepository::validate_rejectsFutureRegistration()
{
    Reader r = validReader();
    r.registeredOn = QDate::currentDate().addDays(1);
    QString error;
    QVERIFY(!ReaderRepository::validate(r, &error));
}

void TestReaderRepository::validate_rejectsReservedAnonPrefix()
{
    Reader r = validReader();
    r.readerNo = QStringLiteral("anon-5");
    QString error;
    QVERIFY(!ReaderRepository::validate(r, &error));
}

// --- запис -----------------------------------------------------------

void TestReaderRepository::insertAssignsIdAndDate()
{
    Reader r = validReader();
    QString error;
    QVERIFY2(m_repo.insert(r, &error), qPrintable(error));
    QVERIFY(r.id > 0);

    const std::optional<Reader> loaded = m_repo.findById(r.id);
    QVERIFY(loaded.has_value());
    QCOMPARE(loaded->lastName, QStringLiteral("Петрова"));
    QCOMPARE(loaded->registeredOn, QDate::currentDate()); // без дата = днес
    QVERIFY(!loaded->isAnonymized());
}

void TestReaderRepository::insertRejectsDuplicateReaderNo()
{
    insertOrFail(validReader());
    Reader other = validReader();
    other.firstName = QStringLiteral("Иван");
    QString error;
    QVERIFY(!m_repo.insert(other, &error));
    QVERIFY(error.contains(QStringLiteral("R-00001")));
}

void TestReaderRepository::suggestReaderNoIsFree()
{
    QCOMPARE(m_repo.suggestReaderNo(), QStringLiteral("R-00001")); // празна база

    insertOrFail(validReader()); // заема R-00001
    Reader manual = validReader();
    manual.readerNo = QStringLiteral("R-00002"); // ръчно въведен "следващият" номер
    insertOrFail(manual);

    const QString suggested = m_repo.suggestReaderNo();
    QVERIFY(!m_repo.findByReaderNo(suggested).has_value()); // свободен е
}

void TestReaderRepository::updateChangesFields()
{
    Reader r = validReader();
    r.id = insertOrFail(r);
    r.phone = QStringLiteral("0899 000 111");
    QString error;
    QVERIFY2(m_repo.update(r, &error), qPrintable(error));
    QCOMPARE(m_repo.findById(r.id)->phone, QStringLiteral("0899 000 111"));
}

void TestReaderRepository::removeWithoutLoans()
{
    const int id = insertOrFail(validReader());
    QString error;
    QVERIFY2(m_repo.remove(id, &error), qPrintable(error));
    QVERIFY(!m_repo.findById(id).has_value());
}

void TestReaderRepository::removeWithLoansIsRejected()
{
    const int id = insertOrFail(validReader());
    addLoan(id, QStringLiteral("2020-01-31"), QStringLiteral("2020-01-20")); // върнато
    QString error;
    QVERIFY(!m_repo.remove(id, &error));
    QVERIFY(error.contains(QStringLiteral("Анонимизирай")));
}

// --- анонимизиране ---------------------------------------------------

void TestReaderRepository::anonymizeClearsPersonalDataAndKeepsLoans()
{
    const int id = insertOrFail(validReader());
    addLoan(id, QStringLiteral("2020-01-31"), QStringLiteral("2020-01-20")); // върнато

    QString error;
    QVERIFY2(m_repo.anonymize(id, &error), qPrintable(error));

    const Reader r = *m_repo.findById(id);
    QVERIFY(r.isAnonymized());
    QCOMPARE(r.anonymizedOn, QDate::currentDate());
    QVERIFY(!r.firstName.contains(QStringLiteral("Мария")));
    QVERIFY(!r.lastName.contains(QStringLiteral("Петрова")));
    QVERIFY(r.phone.isEmpty());
    QVERIFY(r.email.isEmpty());
    QVERIFY(r.readerNo != QStringLiteral("R-00001"));

    // Заеманията са запазени (за статистика).
    QSqlQuery query;
    query.prepare(QStringLiteral("SELECT COUNT(*) FROM loans WHERE reader_id = ?"));
    query.addBindValue(id);
    QVERIFY(query.exec() && query.next());
    QCOMPARE(query.value(0).toInt(), 1);
}

void TestReaderRepository::anonymizeWithActiveLoanIsRejected()
{
    const int id = insertOrFail(validReader());
    addLoan(id, QStringLiteral("2099-01-01")); // невърнато
    QString error;
    QVERIFY(!m_repo.anonymize(id, &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(!m_repo.findById(id)->isAnonymized());
}

void TestReaderRepository::anonymizedReaderCannotBeEdited()
{
    const int id = insertOrFail(validReader());
    QString error;
    QVERIFY(m_repo.anonymize(id, &error));

    Reader r = *m_repo.findById(id);
    r.firstName = QStringLiteral("Мария"); // опит да се върнат данните
    QVERIFY(!m_repo.update(r, &error));
}

void TestReaderRepository::anonymizeTwiceIsRejected()
{
    const int id = insertOrFail(validReader());
    QString error;
    QVERIFY(m_repo.anonymize(id, &error));
    QVERIFY(!m_repo.anonymize(id, &error));
}

// --- търсене ---------------------------------------------------------

void TestReaderRepository::searchIsCaseInsensitive()
{
    insertOrFail(validReader());
    ReaderFilter filter;
    filter.text = QStringLiteral("МАРИЯ ПЕТ"); // име + начало на фамилия
    QCOMPARE(m_repo.search(filter).size(), 1);
    filter.text = QStringLiteral("r-0000");
    QCOMPARE(m_repo.search(filter).size(), 1);
}

void TestReaderRepository::searchHidesAnonymizedByDefault()
{
    const int id = insertOrFail(validReader());
    QString error;
    QVERIFY(m_repo.anonymize(id, &error));

    ReaderFilter filter;
    QCOMPARE(m_repo.search(filter).size(), 0);
    filter.includeAnonymized = true;
    QCOMPARE(m_repo.search(filter).size(), 1);
}

void TestReaderRepository::searchCountsActiveAndOverdueLoans()
{
    const int id = insertOrFail(validReader());
    const QString yesterday = QDate::currentDate().addDays(-1).toString(Qt::ISODate);
    const QString today = QDate::currentDate().toString(Qt::ISODate);
    const QString nextWeek = QDate::currentDate().addDays(7).toString(Qt::ISODate);

    addLoan(id, yesterday);                                 // невърнато, просрочено
    addLoan(id, today);                                     // невърнато, срокът е днес - НЕ е просрочено
    addLoan(id, nextWeek);                                  // невърнато, в срок
    addLoan(id, yesterday, QStringLiteral("2020-01-15"));   // върнато - не се брои

    const QList<ReaderListItem> result = m_repo.search(ReaderFilter{});
    QCOMPARE(result.size(), 1);
    QCOMPARE(result.first().activeLoans, 3);
    QCOMPARE(result.first().overdueLoans, 1);
}


// --- намиране, подреждане и негативни сценарии -------------------------

void TestReaderRepository::findByReaderNoTrimsInput()
{
    const int id = insertOrFail(validReader());
    const std::optional<Reader> found = m_repo.findByReaderNo(QStringLiteral(" R-00001  "));
    QVERIFY(found.has_value());
    QCOMPARE(found->id, id);
    QCOMPARE(found->fullName(), QStringLiteral("Мария Петрова"));
}

void TestReaderRepository::findByReaderNoUnknownIsEmpty()
{
    insertOrFail(validReader());
    QVERIFY(!m_repo.findByReaderNo(QStringLiteral("R-99999")).has_value());
}

void TestReaderRepository::searchByPhone()
{
    insertOrFail(validReader()); // +359 888 123 456
    ReaderFilter filter;
    filter.text = QStringLiteral("888 123");
    QCOMPARE(m_repo.search(filter).size(), 1);
    filter.text = QStringLiteral("777");
    QCOMPARE(m_repo.search(filter).size(), 0);
}

void TestReaderRepository::searchSortsByLastThenFirstName()
{
    auto add = [this](const QString &no, const QString &first, const QString &last) {
        Reader r = validReader();
        r.readerNo = no;
        r.firstName = first;
        r.lastName = last;
        insertOrFail(r);
    };
    add(QStringLiteral("R-1"), QStringLiteral("Иван"), QStringLiteral("Петров"));
    add(QStringLiteral("R-2"), QStringLiteral("Мария"), QStringLiteral("Атанасова"));
    add(QStringLiteral("R-3"), QStringLiteral("Георги"), QStringLiteral("Петров"));

    QStringList order;
    for (const ReaderListItem &item : m_repo.search(ReaderFilter{}))
        order << item.reader.readerNo;
    // По фамилия, а при еднаква фамилия - по име.
    QCOMPARE(order, (QStringList{QStringLiteral("R-2"), QStringLiteral("R-3"), QStringLiteral("R-1")}));
}

void TestReaderRepository::updateRejectsDuplicateReaderNo()
{
    insertOrFail(validReader()); // R-00001
    Reader other = validReader();
    other.readerNo = QStringLiteral("R-00002");
    other.id = insertOrFail(other);

    other.readerNo = QStringLiteral("R-00001");
    QString error;
    QVERIFY(!m_repo.update(other, &error));
    QVERIFY2(error.contains(QStringLiteral("R-00001")), qPrintable(error));
    QCOMPARE(m_repo.findById(other.id)->readerNo, QStringLiteral("R-00002"));
}

void TestReaderRepository::updateUnknownIdIsRejected()
{
    Reader ghost = validReader();
    ghost.id = 999;
    QString error;
    QVERIFY(!m_repo.update(ghost, &error));
    QVERIFY2(error.contains(QStringLiteral("не съществува")), qPrintable(error));
}

void TestReaderRepository::anonymizeUnknownIdIsRejected()
{
    QString error;
    QVERIFY(!m_repo.anonymize(999, &error));
    QVERIFY2(error.contains(QStringLiteral("не съществува")), qPrintable(error));
}

void TestReaderRepository::damagedDatabaseGivesErrorNotCrash()
{
    insertOrFail(validReader());
    QSqlQuery query;
    QVERIFY(query.exec(QStringLiteral("DROP TABLE loans")));

    QString error;
    QVERIFY(m_repo.search(ReaderFilter{}, &error).isEmpty());
    QVERIFY(!error.isEmpty());
}

QTEST_GUILESS_MAIN(TestReaderRepository)
#include "tst_readerrepository.moc"
