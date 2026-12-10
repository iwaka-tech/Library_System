// Тестове за ReportService: справките ФИ-7…ФИ-10.
//
// Данните се създават през истинските repository/service класове, както
// ги създава и програмата - така тестът проверява и връзките между тях.

#include "database.h"
#include "loanservice.h"
#include "materialrepository.h"
#include "readerrepository.h"
#include "reportservice.h"

#include <QSqlQuery>
#include <QtTest>

namespace {
const QDate T(2026, 1, 5);

// Номера на колоните в справките (както са в ReportService).
enum CategoryCol { CatCategory, CatInventoryNo, CatType, CatTitle, CatAuthor, CatYear, CatLocation, CatAvailability };
enum AuthorCol { AuAuthor, AuTitle, AuYear, AuType, AuCategory, AuInventoryNo, AuAvailability };
enum LoanCol { LnReaderNo, LnReader, LnPhone, LnInventoryNo, LnTitle, LnLoanDate, LnDueDate, LnOverdue };
enum OverdueCol { OdReaderNo, OdReader, OdPhone, OdEmail, OdInventoryNo, OdTitle, OdDueDate, OdOverdue };
}

class TestReportService : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void allReportsHaveMatchingColumns();

    // ФИ-7
    void byCategory_onlySelectedCategory();
    void byCategory_allGroupsAndPutsUncategorizedLast();
    void byCategory_showsAvailability();
    void byCategory_excludesWrittenOff();
    void byCategory_unknownCategoryIsError();

    // ФИ-8
    void byAuthor_partialCaseInsensitive();
    void byAuthor_emptyMeansAllWithAuthor();

    // ФИ-9
    void readersWithLoans_onlyActiveLoansGroupedByReader();

    // ФИ-10
    void overdue_onlyPastDueSortedByMostOverdue();
    void overdue_dueTodayIsNotOverdue();

    void authorsAreDistinct();

    void damagedDatabaseGivesError();

private:
    int addCategory(const QString &name);
    int addMaterial(const QString &inventoryNo, const QString &title, const QString &author = QString(),
                    int categoryId = 0, const QString &type = MaterialType::Book);
    int addReader(const QString &readerNo, const QString &firstName, const QString &lastName,
                  const QString &phone = QString());
    int lend(int materialId, int readerId, const QDate &today);
    static QStringList column(const Report &report, int column);

    ReportService m_reports;
    LoanService m_loans;
};

// ---------------------------------------------------------------------

int TestReportService::addCategory(const QString &name)
{
    QSqlQuery query;
    query.prepare(QStringLiteral("INSERT INTO categories (name) VALUES (?)"));
    query.addBindValue(name);
    if (!query.exec())
        qWarning() << "category insert failed";
    return query.lastInsertId().toInt();
}

int TestReportService::addMaterial(const QString &inventoryNo, const QString &title, const QString &author,
                                   int categoryId, const QString &type)
{
    Material m;
    m.inventoryNo = inventoryNo;
    m.title = title;
    m.author = author;
    m.categoryId = categoryId;
    m.type = type;
    QString error;
    if (!MaterialRepository().insert(m, &error))
        qWarning() << "material insert failed:" << error;
    return m.id;
}

int TestReportService::addReader(const QString &readerNo, const QString &firstName, const QString &lastName,
                                 const QString &phone)
{
    Reader r;
    r.readerNo = readerNo;
    r.firstName = firstName;
    r.lastName = lastName;
    r.phone = phone;
    QString error;
    if (!ReaderRepository().insert(r, &error))
        qWarning() << "reader insert failed:" << error;
    return r.id;
}

int TestReportService::lend(int materialId, int readerId, const QDate &today)
{
    QString error;
    const std::optional<int> id = m_loans.lend(materialId, readerId, today, &error);
    if (!id)
        qWarning() << "lend failed:" << error;
    return id.value_or(0);
}

QStringList TestReportService::column(const Report &report, int column)
{
    QStringList values;
    for (const QStringList &row : report.rows)
        values << row.at(column);
    return values;
}

void TestReportService::init()
{
    QString error;
    QVERIFY2(Database::open(QStringLiteral(":memory:"), &error), qPrintable(error));
}

void TestReportService::cleanup()
{
    Database::close();
}

// ---------------------------------------------------------------------

void TestReportService::allReportsHaveMatchingColumns()
{
    // Всеки ред трябва да има точно толкова клетки, колкото заглавия -
    // иначе CSV и печатът биха "разместили" колоните.
    const int category = addCategory(QStringLiteral("Тест"));
    const int material = addMaterial(QStringLiteral("INV-1"), QStringLiteral("Книга"), QStringLiteral("Автор"), category);
    const int reader = addReader(QStringLiteral("R-00001"), QStringLiteral("Иван"), QStringLiteral("Петров"));
    QVERIFY(lend(material, reader, T) > 0);

    const QDate today = T.addDays(40); // за да има и просрочено
    const QList<Report> reports = {m_reports.materialsByCategory(0, today), m_reports.materialsByAuthor(QString(), today),
                                   m_reports.readersWithLoans(today), m_reports.overdueLoans(today)};
    for (const Report &report : reports) {
        QVERIFY2(!report.rows.isEmpty(), qPrintable(report.title));
        QVERIFY(!report.fileStem.isEmpty());
        QCOMPARE(report.date, today);
        for (const QStringList &row : report.rows)
            QCOMPARE(row.size(), report.headers.size());
    }
}

// --- ФИ-7 ------------------------------------------------------------

void TestReportService::byCategory_onlySelectedCategory()
{
    const int children = addCategory(QStringLiteral("Деца"));
    const int science = addCategory(QStringLiteral("Наука"));
    addMaterial(QStringLiteral("INV-1"), QStringLiteral("Приказки"), QString(), children);
    addMaterial(QStringLiteral("INV-2"), QStringLiteral("Физика"), QString(), science);
    addMaterial(QStringLiteral("INV-3"), QStringLiteral("Басни"), QString(), children);

    const Report report = m_reports.materialsByCategory(children, T);
    QCOMPARE(column(report, CatTitle), (QStringList{QStringLiteral("Басни"), QStringLiteral("Приказки")}));
    QCOMPARE(report.criteria, QStringLiteral("Категория: Деца"));
    QCOMPARE(report.summary, QStringLiteral("Материали: 2"));
}

void TestReportService::byCategory_allGroupsAndPutsUncategorizedLast()
{
    const int b = addCategory(QStringLiteral("Б-категория"));
    const int a = addCategory(QStringLiteral("А-категория"));
    addMaterial(QStringLiteral("INV-1"), QStringLiteral("Без"), QString(), 0);
    addMaterial(QStringLiteral("INV-2"), QStringLiteral("Второ"), QString(), b);
    addMaterial(QStringLiteral("INV-3"), QStringLiteral("Първо"), QString(), a);

    const Report report = m_reports.materialsByCategory(0, T);
    QCOMPARE(column(report, CatCategory), (QStringList{QStringLiteral("А-категория"), QStringLiteral("Б-категория"),
                                                       QStringLiteral("(без категория)")}));
    QCOMPARE(report.criteria, QStringLiteral("Всички категории"));
}

void TestReportService::byCategory_showsAvailability()
{
    const int free = addMaterial(QStringLiteral("INV-1"), QStringLiteral("Свободна"));
    const int borrowed = addMaterial(QStringLiteral("INV-2"), QStringLiteral("Заета"));
    const int reader = addReader(QStringLiteral("R-00001"), QStringLiteral("Иван"), QStringLiteral("Петров"));
    QVERIFY(lend(borrowed, reader, T) > 0);
    Q_UNUSED(free);

    const Report report = m_reports.materialsByCategory(0, T);
    // Подредени по заглавие: "Заета" < "Свободна".
    QCOMPARE(column(report, CatAvailability),
             (QStringList{QStringLiteral("Зает до %1").arg(T.addDays(30).toString(QStringLiteral("dd.MM.yyyy"))),
                          QStringLiteral("Свободен")}));
    QCOMPARE(report.rows.first().at(CatType), QStringLiteral("Книга")); // код "book" -> текст
}

void TestReportService::byCategory_excludesWrittenOff()
{
    addMaterial(QStringLiteral("INV-1"), QStringLiteral("Налична"));
    const int lost = addMaterial(QStringLiteral("INV-2"), QStringLiteral("Изгубена"));
    QString error;
    QVERIFY2(MaterialRepository().setStatus(lost, MaterialStatus::Lost, &error), qPrintable(error));

    const Report report = m_reports.materialsByCategory(0, T);
    QCOMPARE(column(report, CatTitle), QStringList{QStringLiteral("Налична")});
}

void TestReportService::byCategory_unknownCategoryIsError()
{
    QString error;
    const Report report = m_reports.materialsByCategory(999, T, &error);
    QVERIFY(!error.isEmpty());
    QVERIFY(report.rows.isEmpty());
}

// --- ФИ-8 ------------------------------------------------------------

void TestReportService::byAuthor_partialCaseInsensitive()
{
    addMaterial(QStringLiteral("INV-1"), QStringLiteral("Под игото"), QStringLiteral("Иван Вазов"));
    addMaterial(QStringLiteral("INV-2"), QStringLiteral("Чичовци"), QStringLiteral("Иван Вазов"));
    addMaterial(QStringLiteral("INV-3"), QStringLiteral("Бай Ганьо"), QStringLiteral("Алеко Константинов"));
    addMaterial(QStringLiteral("INV-4"), QStringLiteral("Без автор"));

    // Малки букви и само част от името - кирилицата не е по силите на LIKE.
    const Report report = m_reports.materialsByAuthor(QStringLiteral("  вазов "), T);
    QCOMPARE(column(report, AuTitle), (QStringList{QStringLiteral("Под игото"), QStringLiteral("Чичовци")}));
    QCOMPARE(report.criteria, QStringLiteral("Автор: „вазов“"));
    QCOMPARE(report.summary, QStringLiteral("Материали: 2 · Автори: 1"));
}

void TestReportService::byAuthor_emptyMeansAllWithAuthor()
{
    addMaterial(QStringLiteral("INV-1"), QStringLiteral("Под игото"), QStringLiteral("Иван Вазов"));
    addMaterial(QStringLiteral("INV-2"), QStringLiteral("Бай Ганьо"), QStringLiteral("Алеко Константинов"));
    addMaterial(QStringLiteral("INV-3"), QStringLiteral("Без автор"));

    const Report report = m_reports.materialsByAuthor(QString(), T);
    // Подредени по автор; материалът без автор не участва.
    QCOMPARE(column(report, AuAuthor),
             (QStringList{QStringLiteral("Алеко Константинов"), QStringLiteral("Иван Вазов")}));
}

// --- ФИ-9 ------------------------------------------------------------

void TestReportService::readersWithLoans_onlyActiveLoansGroupedByReader()
{
    const int ivan = addReader(QStringLiteral("R-00001"), QStringLiteral("Иван"), QStringLiteral("Петров"),
                               QStringLiteral("0888 123 456"));
    const int maria = addReader(QStringLiteral("R-00002"), QStringLiteral("Мария"), QStringLiteral("Атанасова"));
    addReader(QStringLiteral("R-00003"), QStringLiteral("Без"), QStringLiteral("Заемания"));

    QVERIFY(lend(addMaterial(QStringLiteral("INV-1"), QStringLiteral("Книга 1")), ivan, T) > 0);
    QVERIFY(lend(addMaterial(QStringLiteral("INV-2"), QStringLiteral("Списание"), QString(), 0, MaterialType::Magazine),
                 ivan, T) > 0);
    QVERIFY(lend(addMaterial(QStringLiteral("INV-3"), QStringLiteral("Книга 3")), maria, T) > 0);
    // Върнатото заемане не е "текущо" и не влиза в справката.
    const int returned = lend(addMaterial(QStringLiteral("INV-4"), QStringLiteral("Върната")), maria, T);
    QString error;
    QVERIFY(m_loans.returnLoan(returned, T.addDays(1), T.addDays(1), &error));

    const Report report = m_reports.readersWithLoans(T.addDays(10));
    // По фамилия: Атанасова преди Петров; при Петров - по срок (списанието е с 7 дни).
    QCOMPARE(column(report, LnInventoryNo),
             (QStringList{QStringLiteral("INV-3"), QStringLiteral("INV-2"), QStringLiteral("INV-1")}));
    QCOMPARE(column(report, LnReader).last(), QStringLiteral("Иван Петров"));
    QCOMPARE(report.rows.last().at(LnPhone), QStringLiteral("0888 123 456"));
    // Към T+10 списанието (срок T+7) е 3 дни просрочено, книгите - не.
    QCOMPARE(column(report, LnOverdue), (QStringList{QStringLiteral("0"), QStringLiteral("3"), QStringLiteral("0")}));
    QCOMPARE(report.summary, QStringLiteral("Читатели: 2 · Заети материали: 3"));
}

// --- ФИ-10 -----------------------------------------------------------

void TestReportService::overdue_onlyPastDueSortedByMostOverdue()
{
    const int reader = addReader(QStringLiteral("R-00001"), QStringLiteral("Иван"), QStringLiteral("Петров"));
    // Заемаме на различни дни, за да са различни сроковете.
    QVERIFY(lend(addMaterial(QStringLiteral("BOOK"), QStringLiteral("Книга")), reader, T) > 0);          // срок T+30
    QVERIFY(lend(addMaterial(QStringLiteral("MAG"), QStringLiteral("Списание"), QString(), 0, MaterialType::Magazine),
                 reader, T) > 0);                                                                         // срок T+7
    QVERIFY(lend(addMaterial(QStringLiteral("OTHER"), QStringLiteral("Друго"), QString(), 0, MaterialType::Other),
                 reader, T) > 0);                                                                         // срок T+14

    const Report report = m_reports.overdueLoans(T.addDays(20));
    // Книгата (срок T+30) още не е просрочена; най-просроченото е отгоре.
    QCOMPARE(column(report, OdInventoryNo), (QStringList{QStringLiteral("MAG"), QStringLiteral("OTHER")}));
    QCOMPARE(column(report, OdOverdue), (QStringList{QStringLiteral("13"), QStringLiteral("6")}));
    QCOMPARE(report.summary, QStringLiteral("Просрочени заемания: 2 · Читатели: 1"));
}

void TestReportService::overdue_dueTodayIsNotOverdue()
{
    const int reader = addReader(QStringLiteral("R-00001"), QStringLiteral("Иван"), QStringLiteral("Петров"));
    QVERIFY(lend(addMaterial(QStringLiteral("INV-1"), QStringLiteral("Книга")), reader, T) > 0);

    QVERIFY(m_reports.overdueLoans(T.addDays(30)).rows.isEmpty()); // денят на срока
    QCOMPARE(m_reports.overdueLoans(T.addDays(31)).rowCount(), 1);
}

void TestReportService::authorsAreDistinct()
{
    addMaterial(QStringLiteral("INV-1"), QStringLiteral("Под игото"), QStringLiteral("Иван Вазов"));
    addMaterial(QStringLiteral("INV-2"), QStringLiteral("Чичовци"), QStringLiteral("Иван Вазов"));
    addMaterial(QStringLiteral("INV-3"), QStringLiteral("Бай Ганьо"), QStringLiteral("Алеко Константинов"));
    addMaterial(QStringLiteral("INV-4"), QStringLiteral("Без автор"));

    QCOMPARE(m_reports.authors(), (QStringList{QStringLiteral("Алеко Константинов"), QStringLiteral("Иван Вазов")}));
}


void TestReportService::damagedDatabaseGivesError()
{
    addMaterial(QStringLiteral("INV-1"), QStringLiteral("Книга"), QStringLiteral("Автор"));
    QSqlQuery query;
    QVERIFY(query.exec(QStringLiteral("DROP TABLE loans")));

    // Всяка справка трябва да обясни грешката, вместо да покаже празна
    // таблица, която би изглеждала като "няма данни".
    QString error;
    QVERIFY(m_reports.materialsByCategory(0, T, &error).rows.isEmpty());
    QVERIFY(!error.isEmpty());
    error.clear();
    QVERIFY(m_reports.materialsByAuthor(QString(), T, &error).rows.isEmpty());
    QVERIFY(!error.isEmpty());
    error.clear();
    QVERIFY(m_reports.readersWithLoans(T, &error).rows.isEmpty());
    QVERIFY(!error.isEmpty());
    error.clear();
    QVERIFY(m_reports.overdueLoans(T, &error).rows.isEmpty());
    QVERIFY(!error.isEmpty());
}

QTEST_GUILESS_MAIN(TestReportService)
#include "tst_reportservice.moc"
