// Тестове за LoanService: заемане, връщане, подновяване и търсене
// (ФИ-5, ФИ-6, ФИ-14; БП-1, БП-2, БП-4, БП-8…БП-11, БП-13).
//
// "Днес" се подава като параметър, затова тестовете могат да "пътуват във
// времето": заемаме на дата T и проверяваме какво става на T+30, T+31...

#include "database.h"
#include "loanrules.h"
#include "loanservice.h"
#include "materialrepository.h"
#include "readerrepository.h"

#include <QSqlQuery>
#include <QSqlDatabase>
#include <QtTest>

namespace {
const QDate T(2026, 1, 5); // ден на заемане в повечето тестове
}

class TestLoanService : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    // --- заемане ---
    void lend_bookGetsThirtyDays();
    void lend_magazineGetsSevenDays();
    void lend_rejectsBorrowedMaterial();
    void lend_rejectsWrittenOffMaterial_data();
    void lend_rejectsWrittenOffMaterial();
    void lend_rejectsAnonymizedReader();
    void lend_rejectsUnknownMaterialOrReader();
    void lend_rejectsReaderWithOverdue();
    void lend_allowedOnDueDay();
    void lend_respectsLimit();
    void lend_failureWritesNothing();

    // --- връщане ---
    void return_inTimeGivesZero();
    void return_lateGivesOverdueDays();
    void return_twiceIsRejected();
    void return_beforeLoanDateIsRejected();
    void return_inFutureIsRejected();
    void return_allowsLendingAgain();

    // --- подновяване ---
    void renew_extendsFromToday();
    void renew_atMostTwice();
    void renew_overdueIsRejected();
    void renew_onDueDayIsAllowed();
    void renew_returnedIsRejected();

    // --- търсене и броене ---
    void search_statusFilter();
    void search_textIsCaseInsensitive();
    void search_order();
    void search_onlyOneReader();
    void counts();

    // --- грешни входни данни и повредена база ---
    void unknownLoanIsRejected();
    void returnWithInvalidDateIsRejected();
    void damagedDatabaseLendFailsCleanly();

private:
    int addMaterial(const QString &inventoryNo, const QString &type = MaterialType::Book,
                    const QString &title = QStringLiteral("Под игото"));
    int addReader(const QString &readerNo);
    int lendOrWarn(int materialId, int readerId, const QDate &today);
    static int loanRowCount();

    LoanService m_service;
};

// ---------------------------------------------------------------------

int TestLoanService::addMaterial(const QString &inventoryNo, const QString &type, const QString &title)
{
    Material m;
    m.inventoryNo = inventoryNo;
    m.type = type;
    m.title = title;
    QString error;
    if (!MaterialRepository().insert(m, &error))
        qWarning() << "material insert failed:" << error;
    return m.id;
}

int TestLoanService::addReader(const QString &readerNo)
{
    Reader r;
    r.readerNo = readerNo;
    r.firstName = QStringLiteral("Мария");
    r.lastName = QStringLiteral("Петрова");
    QString error;
    if (!ReaderRepository().insert(r, &error))
        qWarning() << "reader insert failed:" << error;
    return r.id;
}

int TestLoanService::lendOrWarn(int materialId, int readerId, const QDate &today)
{
    QString error;
    const std::optional<int> id = m_service.lend(materialId, readerId, today, &error);
    if (!id) {
        qWarning() << "lend failed:" << error;
        return 0;
    }
    return *id;
}

int TestLoanService::loanRowCount()
{
    QSqlQuery query(QStringLiteral("SELECT COUNT(*) FROM loans"));
    return query.next() ? query.value(0).toInt() : -1;
}

void TestLoanService::init()
{
    QString error;
    QVERIFY2(Database::open(QStringLiteral(":memory:"), &error), qPrintable(error));
}

void TestLoanService::cleanup()
{
    Database::close();
}

// --- заемане ---------------------------------------------------------

void TestLoanService::lend_bookGetsThirtyDays()
{
    const int material = addMaterial(QStringLiteral("INV-1"));
    const int reader = addReader(QStringLiteral("R-00001"));

    const int loanId = lendOrWarn(material, reader, T);
    QVERIFY(loanId > 0);

    const std::optional<Loan> loan = m_service.findById(loanId);
    QVERIFY(loan.has_value());
    QCOMPARE(loan->materialId, material);
    QCOMPARE(loan->readerId, reader);
    QCOMPARE(loan->loanDate, T);
    QCOMPARE(loan->dueDate, T.addDays(30));
    QVERIFY(!loan->isReturned());
    QCOMPARE(loan->renewalCount, 0);

    QVERIFY(m_service.activeLoanForMaterial(material).has_value());
    QVERIFY(MaterialRepository().isBorrowed(material));
}

void TestLoanService::lend_magazineGetsSevenDays()
{
    const int material = addMaterial(QStringLiteral("INV-1"), MaterialType::Magazine);
    const int reader = addReader(QStringLiteral("R-00001"));

    const int loanId = lendOrWarn(material, reader, T);
    QVERIFY(loanId > 0);
    QCOMPARE(m_service.findById(loanId)->dueDate, T.addDays(7));
}

void TestLoanService::lend_rejectsBorrowedMaterial()
{
    // БП-1
    const int material = addMaterial(QStringLiteral("INV-1"));
    const int first = addReader(QStringLiteral("R-00001"));
    const int second = addReader(QStringLiteral("R-00002"));
    QVERIFY(lendOrWarn(material, first, T) > 0);

    QString error;
    QVERIFY(!m_service.lend(material, second, T, &error));
    // Съобщението казва кога ще се освободи.
    QVERIFY2(error.contains(T.addDays(30).toString(QStringLiteral("dd.MM.yyyy"))), qPrintable(error));
}

void TestLoanService::lend_rejectsWrittenOffMaterial_data()
{
    QTest::addColumn<QString>("status");
    QTest::newRow("изгубен") << MaterialStatus::Lost;
    QTest::newRow("бракуван") << MaterialStatus::WrittenOff;
}

void TestLoanService::lend_rejectsWrittenOffMaterial()
{
    // БП-8
    QFETCH(QString, status);
    const int material = addMaterial(QStringLiteral("INV-1"));
    const int reader = addReader(QStringLiteral("R-00001"));
    QString error;
    QVERIFY2(MaterialRepository().setStatus(material, status, &error), qPrintable(error));

    QVERIFY(!m_service.lend(material, reader, T, &error));
    QVERIFY(!error.isEmpty());
    QCOMPARE(loanRowCount(), 0);
}

void TestLoanService::lend_rejectsAnonymizedReader()
{
    // БП-13
    const int material = addMaterial(QStringLiteral("INV-1"));
    const int reader = addReader(QStringLiteral("R-00001"));
    QString error;
    QVERIFY2(ReaderRepository().anonymize(reader, &error), qPrintable(error));

    QVERIFY(!m_service.lend(material, reader, T, &error));
    QVERIFY(error.contains(QStringLiteral("анонимизиран")));
}

void TestLoanService::lend_rejectsUnknownMaterialOrReader()
{
    const int material = addMaterial(QStringLiteral("INV-1"));
    const int reader = addReader(QStringLiteral("R-00001"));
    QString error;
    QVERIFY(!m_service.lend(999, reader, T, &error));
    QVERIFY(!error.isEmpty());
    error.clear();
    QVERIFY(!m_service.lend(material, 999, T, &error));
    QVERIFY(!error.isEmpty());
    QCOMPARE(loanRowCount(), 0);
}

void TestLoanService::lend_rejectsReaderWithOverdue()
{
    // БП-10: книгата е заета на T, срок T+30. На T+31 е просрочена.
    const int first = addMaterial(QStringLiteral("INV-1"));
    const int second = addMaterial(QStringLiteral("INV-2"));
    const int reader = addReader(QStringLiteral("R-00001"));
    QVERIFY(lendOrWarn(first, reader, T) > 0);

    QString error;
    QVERIFY(!m_service.lend(second, reader, T.addDays(31), &error));
    QVERIFY2(error.contains(QStringLiteral("просрочен")), qPrintable(error));
}

void TestLoanService::lend_allowedOnDueDay()
{
    // Гранична стойност: в деня на срока заемането още НЕ е просрочено.
    const int first = addMaterial(QStringLiteral("INV-1"));
    const int second = addMaterial(QStringLiteral("INV-2"));
    const int reader = addReader(QStringLiteral("R-00001"));
    QVERIFY(lendOrWarn(first, reader, T) > 0);

    QVERIFY(lendOrWarn(second, reader, T.addDays(30)) > 0);
}

void TestLoanService::lend_respectsLimit()
{
    // БП-9: най-много MaxActiveLoans едновременно.
    const int reader = addReader(QStringLiteral("R-00001"));
    QList<int> loans;
    for (int i = 1; i <= LoanRules::MaxActiveLoans; ++i) {
        const int material = addMaterial(QStringLiteral("INV-%1").arg(i));
        loans << lendOrWarn(material, reader, T);
        QVERIFY(loans.last() > 0);
    }

    const int extra = addMaterial(QStringLiteral("INV-EXTRA"));
    QString error;
    QVERIFY(!m_service.lend(extra, reader, T, &error));
    QVERIFY2(error.contains(QString::number(LoanRules::MaxActiveLoans)), qPrintable(error));

    // След връщане на една книга - отново може.
    QVERIFY(m_service.returnLoan(loans.first(), T, T, &error));
    QVERIFY(lendOrWarn(extra, reader, T) > 0);
}

void TestLoanService::lend_failureWritesNothing()
{
    // Отказано заемане не оставя ред в базата (транзакцията е отменена),
    // а следващото успешно заемане работи нормално.
    const int material = addMaterial(QStringLiteral("INV-1"));
    const int reader = addReader(QStringLiteral("R-00001"));
    QString error;
    QVERIFY(!m_service.lend(material, 999, T, &error));
    QCOMPARE(loanRowCount(), 0);

    QVERIFY(lendOrWarn(material, reader, T) > 0);
    QCOMPARE(loanRowCount(), 1);
}

// --- връщане ---------------------------------------------------------

void TestLoanService::return_inTimeGivesZero()
{
    const int material = addMaterial(QStringLiteral("INV-1"));
    const int reader = addReader(QStringLiteral("R-00001"));
    const int loanId = lendOrWarn(material, reader, T);

    QString error;
    const std::optional<int> overdue = m_service.returnLoan(loanId, T.addDays(10), T.addDays(10), &error);
    QVERIFY2(overdue.has_value(), qPrintable(error));
    QCOMPARE(*overdue, 0);

    const std::optional<Loan> loan = m_service.findById(loanId);
    QCOMPARE(loan->returnDate, T.addDays(10));
    QVERIFY(!m_service.activeLoanForMaterial(material).has_value());
    QVERIFY(!MaterialRepository().isBorrowed(material));
}

void TestLoanService::return_lateGivesOverdueDays()
{
    // БП-4: срок T+30, върнат на T+35 -> 5 дни просрочие.
    const int material = addMaterial(QStringLiteral("INV-1"));
    const int reader = addReader(QStringLiteral("R-00001"));
    const int loanId = lendOrWarn(material, reader, T);

    QString error;
    const std::optional<int> overdue = m_service.returnLoan(loanId, T.addDays(35), T.addDays(40), &error);
    QVERIFY2(overdue.has_value(), qPrintable(error));
    QCOMPARE(*overdue, 5);
}

void TestLoanService::return_twiceIsRejected()
{
    const int material = addMaterial(QStringLiteral("INV-1"));
    const int reader = addReader(QStringLiteral("R-00001"));
    const int loanId = lendOrWarn(material, reader, T);

    QString error;
    QVERIFY(m_service.returnLoan(loanId, T.addDays(1), T.addDays(1), &error));
    QVERIFY(!m_service.returnLoan(loanId, T.addDays(2), T.addDays(2), &error));
    QVERIFY(error.contains(QStringLiteral("вече е върнат")));
    // Първата дата не е презаписана.
    QCOMPARE(m_service.findById(loanId)->returnDate, T.addDays(1));
}

void TestLoanService::return_beforeLoanDateIsRejected()
{
    // БП-2
    const int material = addMaterial(QStringLiteral("INV-1"));
    const int reader = addReader(QStringLiteral("R-00001"));
    const int loanId = lendOrWarn(material, reader, T);

    QString error;
    QVERIFY(!m_service.returnLoan(loanId, T.addDays(-1), T, &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(!m_service.findById(loanId)->isReturned());
}

void TestLoanService::return_inFutureIsRejected()
{
    const int material = addMaterial(QStringLiteral("INV-1"));
    const int reader = addReader(QStringLiteral("R-00001"));
    const int loanId = lendOrWarn(material, reader, T);

    QString error;
    QVERIFY(!m_service.returnLoan(loanId, T.addDays(5), T.addDays(4), &error));
    QVERIFY(!m_service.findById(loanId)->isReturned());
}

void TestLoanService::return_allowsLendingAgain()
{
    // След връщане същият материал може да се заеме отново - частичният
    // уникален индекс брани само НЕвърнатите заемания.
    const int material = addMaterial(QStringLiteral("INV-1"));
    const int first = addReader(QStringLiteral("R-00001"));
    const int second = addReader(QStringLiteral("R-00002"));
    const int loanId = lendOrWarn(material, first, T);

    QString error;
    QVERIFY(m_service.returnLoan(loanId, T.addDays(3), T.addDays(3), &error));
    QVERIFY(lendOrWarn(material, second, T.addDays(3)) > 0);
    QCOMPARE(loanRowCount(), 2);
}

// --- подновяване -----------------------------------------------------

void TestLoanService::renew_extendsFromToday()
{
    // БП-11: новият срок = днес + срока за вида (не стария срок + срока).
    const int material = addMaterial(QStringLiteral("INV-1"));
    const int reader = addReader(QStringLiteral("R-00001"));
    const int loanId = lendOrWarn(material, reader, T);

    QString error;
    const std::optional<QDate> newDue = m_service.renew(loanId, T.addDays(10), &error);
    QVERIFY2(newDue.has_value(), qPrintable(error));
    QCOMPARE(*newDue, T.addDays(40));

    const std::optional<Loan> loan = m_service.findById(loanId);
    QCOMPARE(loan->dueDate, T.addDays(40));
    QCOMPARE(loan->renewalCount, 1);
}

void TestLoanService::renew_atMostTwice()
{
    const int material = addMaterial(QStringLiteral("INV-1"));
    const int reader = addReader(QStringLiteral("R-00001"));
    const int loanId = lendOrWarn(material, reader, T);

    QString error;
    for (int i = 1; i <= LoanRules::MaxRenewals; ++i)
        QVERIFY2(m_service.renew(loanId, T.addDays(i), &error), qPrintable(error));

    QVERIFY(!m_service.renew(loanId, T.addDays(5), &error));
    QVERIFY(error.contains(QStringLiteral("максимумът")));
    QCOMPARE(m_service.findById(loanId)->renewalCount, LoanRules::MaxRenewals);
}

void TestLoanService::renew_overdueIsRejected()
{
    const int material = addMaterial(QStringLiteral("INV-1"));
    const int reader = addReader(QStringLiteral("R-00001"));
    const int loanId = lendOrWarn(material, reader, T);

    QString error;
    QVERIFY(!m_service.renew(loanId, T.addDays(31), &error));
    QVERIFY(error.contains(QStringLiteral("Просрочено")));
    QCOMPARE(m_service.findById(loanId)->dueDate, T.addDays(30));
}

void TestLoanService::renew_onDueDayIsAllowed()
{
    const int material = addMaterial(QStringLiteral("INV-1"));
    const int reader = addReader(QStringLiteral("R-00001"));
    const int loanId = lendOrWarn(material, reader, T);

    QString error;
    const std::optional<QDate> newDue = m_service.renew(loanId, T.addDays(30), &error);
    QVERIFY2(newDue.has_value(), qPrintable(error));
    QCOMPARE(*newDue, T.addDays(60));
}

void TestLoanService::renew_returnedIsRejected()
{
    const int material = addMaterial(QStringLiteral("INV-1"));
    const int reader = addReader(QStringLiteral("R-00001"));
    const int loanId = lendOrWarn(material, reader, T);

    QString error;
    QVERIFY(m_service.returnLoan(loanId, T.addDays(1), T.addDays(1), &error));
    QVERIFY(!m_service.renew(loanId, T.addDays(2), &error));
    QVERIFY(error.contains(QStringLiteral("върнат")));
}

// --- търсене и броене ------------------------------------------------

void TestLoanService::search_statusFilter()
{
    // Три заемания към ден T+20:
    //   книга    - срок T+30 -> активно, не е просрочено
    //   списание - срок T+7  -> активно и просрочено
    //   друго    - върнато
    const int reader = addReader(QStringLiteral("R-00001"));
    QVERIFY(lendOrWarn(addMaterial(QStringLiteral("INV-1"), MaterialType::Book), reader, T) > 0);
    QVERIFY(lendOrWarn(addMaterial(QStringLiteral("INV-2"), MaterialType::Magazine), reader, T) > 0);
    const int returned = lendOrWarn(addMaterial(QStringLiteral("INV-3"), MaterialType::Other), reader, T);
    QString error;
    QVERIFY(m_service.returnLoan(returned, T.addDays(2), T.addDays(2), &error));

    const QDate today = T.addDays(20);
    auto count = [&](LoanFilter::Status status) {
        LoanFilter filter;
        filter.status = status;
        return m_service.search(filter, today).size();
    };
    QCOMPARE(count(LoanFilter::Status::Active), 2);
    QCOMPARE(count(LoanFilter::Status::Overdue), 1);
    QCOMPARE(count(LoanFilter::Status::Returned), 1);
    QCOMPARE(count(LoanFilter::Status::All), 3);

    LoanFilter overdueFilter;
    overdueFilter.status = LoanFilter::Status::Overdue;
    const QList<LoanListItem> overdue = m_service.search(overdueFilter, today);
    QCOMPARE(overdue.first().inventoryNo, QStringLiteral("INV-2"));
    QCOMPARE(overdue.first().overdueDays, 13); // срок T+7, днес T+20
    QCOMPARE(overdue.first().readerName, QStringLiteral("Мария Петрова"));
}

void TestLoanService::search_textIsCaseInsensitive()
{
    // Кирилица: SQLite LIKE не би намерил "под" в "Под игото",
    // затова филтърът по текст е в C++.
    const int reader = addReader(QStringLiteral("R-00001"));
    QVERIFY(lendOrWarn(addMaterial(QStringLiteral("INV-1"), MaterialType::Book, QStringLiteral("Под игото")), reader, T) > 0);
    QVERIFY(lendOrWarn(addMaterial(QStringLiteral("INV-2"), MaterialType::Book, QStringLiteral("Тютюн")), reader, T) > 0);

    LoanFilter filter;
    filter.text = QStringLiteral("под");
    const QList<LoanListItem> found = m_service.search(filter, T);
    QCOMPARE(found.size(), 1);
    QCOMPARE(found.first().title, QStringLiteral("Под игото"));

    filter.text = QStringLiteral("петрова"); // по името на читателя
    QCOMPARE(m_service.search(filter, T).size(), 2);
}

void TestLoanService::search_onlyOneReader()
{
    // "Моите заемания": читателят вижда само своите, вкл. върнатите.
    const int r1 = addReader(QStringLiteral("R-1"));
    const int r2 = addReader(QStringLiteral("R-2"));
    const int a = lendOrWarn(addMaterial(QStringLiteral("INV-1")), r1, T);
    lendOrWarn(addMaterial(QStringLiteral("INV-2")), r2, T);
    lendOrWarn(addMaterial(QStringLiteral("INV-3")), r1, T);
    QString error;
    QVERIFY2(m_service.returnLoan(a, T.addDays(3), T.addDays(3), &error), qPrintable(error));

    LoanFilter filter;
    filter.status = LoanFilter::Status::All;
    filter.readerId = r1;
    const QList<LoanListItem> mine = m_service.search(filter, T.addDays(5), &error);
    QCOMPARE(mine.size(), 2);
    for (const LoanListItem &item : mine)
        QCOMPARE(item.loan.readerId, r1);

    filter.status = LoanFilter::Status::Active; // заедно с филтъра по състояние
    QCOMPARE(m_service.search(filter, T.addDays(5)).size(), 1);
}

void TestLoanService::search_order()
{
    const int reader = addReader(QStringLiteral("R-00001"));
    // Невърнати: по срок, най-ранният отгоре.
    QVERIFY(lendOrWarn(addMaterial(QStringLiteral("BOOK"), MaterialType::Book), reader, T) > 0);       // T+30
    QVERIFY(lendOrWarn(addMaterial(QStringLiteral("MAG"), MaterialType::Magazine), reader, T) > 0);    // T+7
    QVERIFY(lendOrWarn(addMaterial(QStringLiteral("OTHER"), MaterialType::Other), reader, T) > 0);     // T+14

    // Върнати: най-скоро върнатият отгоре, независимо от срока.
    const int earlyDue = lendOrWarn(addMaterial(QStringLiteral("R-MAG"), MaterialType::Magazine), reader, T); // срок T+7
    const int lateDue = lendOrWarn(addMaterial(QStringLiteral("R-BOOK"), MaterialType::Book), reader, T);     // срок T+30
    QString error;
    QVERIFY(m_service.returnLoan(earlyDue, T.addDays(2), T.addDays(5), &error));
    QVERIFY(m_service.returnLoan(lateDue, T.addDays(5), T.addDays(5), &error));

    LoanFilter filter;
    filter.status = LoanFilter::Status::All;
    QStringList order;
    for (const LoanListItem &item : m_service.search(filter, T.addDays(5)))
        order << item.inventoryNo;
    // R-BOOK е върнат по-късно (T+5), макар срокът му да е по-далечен.
    QCOMPARE(order, (QStringList{QStringLiteral("MAG"), QStringLiteral("OTHER"), QStringLiteral("BOOK"),
                                 QStringLiteral("R-BOOK"), QStringLiteral("R-MAG")}));
}

void TestLoanService::counts()
{
    const int reader = addReader(QStringLiteral("R-00001"));
    QVERIFY(lendOrWarn(addMaterial(QStringLiteral("INV-1"), MaterialType::Book), reader, T) > 0);     // T+30
    QVERIFY(lendOrWarn(addMaterial(QStringLiteral("INV-2"), MaterialType::Magazine), reader, T) > 0); // T+7

    QCOMPARE(m_service.activeLoanCount(reader), 2);
    QCOMPARE(m_service.overdueLoanCount(reader, T.addDays(7)), 0); // в деня на срока
    QCOMPARE(m_service.overdueLoanCount(reader, T.addDays(8)), 1);
    QCOMPARE(m_service.overdueLoanCount(reader, T.addDays(31)), 2);
}


// --- грешни входни данни и повредена база ------------------------------

void TestLoanService::unknownLoanIsRejected()
{
    QVERIFY(!m_service.findById(999).has_value());

    QString error;
    QVERIFY(!m_service.returnLoan(999, T, T, &error));
    QVERIFY2(error.contains(QStringLiteral("Няма такова заемане")), qPrintable(error));
    error.clear();
    QVERIFY(!m_service.renew(999, T, &error));
    QVERIFY2(error.contains(QStringLiteral("Няма такова заемане")), qPrintable(error));
}

void TestLoanService::returnWithInvalidDateIsRejected()
{
    const int material = addMaterial(QStringLiteral("INV-1"));
    const int reader = addReader(QStringLiteral("R-00001"));
    const int loanId = lendOrWarn(material, reader, T);

    QString error;
    QVERIFY(!m_service.returnLoan(loanId, QDate(), T, &error));
    QVERIFY2(error.contains(QStringLiteral("Невалидна дата")), qPrintable(error));
    QVERIFY(!m_service.findById(loanId)->isReturned());
}

void TestLoanService::damagedDatabaseLendFailsCleanly()
{
    // Повредена база: заемането трябва да откаже със съобщение и да
    // отмени транзакцията (иначе следващата операция би "увиснала").
    const int material = addMaterial(QStringLiteral("INV-1"));
    const int reader = addReader(QStringLiteral("R-00001"));
    QSqlQuery query;
    QVERIFY(query.exec(QStringLiteral("DROP TABLE loans")));

    QString error;
    QVERIFY(!m_service.lend(material, reader, T, &error));
    QVERIFY2(error.contains(QStringLiteral("не е записано")), qPrintable(error));

    // Няма останала отворена транзакция - нова може да започне.
    QSqlDatabase db = QSqlDatabase::database();
    QVERIFY(db.transaction());
    QVERIFY(db.rollback());
}

QTEST_GUILESS_MAIN(TestLoanService)
#include "tst_loanservice.moc"
