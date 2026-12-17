// Тестове за статистиката на четенето: запис на сесии, филтри по период
// и по група студенти, класации и разпределение по ден/час.

#include "database.h"
#include "readingstats.h"
#include "studentrepository.h"

#include <QSqlError>
#include <QSqlQuery>
#include <QtTest>

class TestReadingStats : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup() { Database::close(); }

    void recordSession_validation();
    void emptyDatabase();
    void summaryCountsDistinct();
    void topEditionsOrder();
    void topEditionsLimit();
    void categoriesIncludeUncategorized();
    void periodFilterIncludesLastDay();
    void groupFilterUsesProfile();
    void groupFilterCombinesFields();
    void weekdayAndHour();
    void deletingStudentRemovesSessions();
    void formatMinutes();

private:
    int addEdition(const QString &title, int categoryId, const QString &sha);
    QDateTime at(const QString &iso) const { return QDateTime::fromString(iso, Qt::ISODate); }
    int m_a = 0, m_b = 0, m_c = 0; // издания
    int m_course = 0;               // id на поле "Курс"
};

int TestReadingStats::addEdition(const QString &title, int categoryId, const QString &sha)
{
    QSqlQuery q;
    q.prepare("INSERT INTO e_editions (title, author, category_id, file_name, format, file_size, sha256)"
              " VALUES (?, 'Автор', ?, 'f.pdf', 'pdf', 10, ?)");
    q.addBindValue(title);
    q.addBindValue(categoryId > 0 ? QVariant(categoryId) : QVariant());
    q.addBindValue(sha.repeated(64 / sha.size()));
    if (!q.exec())
        qFatal("%s", qPrintable(q.lastError().text()));
    return q.lastInsertId().toInt();
}

void TestReadingStats::init()
{
    QVERIFY(Database::open(":memory:", nullptr));
    // Категории 1 и 4 са от началните (seed.sql).
    m_a = addEdition("Под игото", 1, "a");
    m_b = addEdition("Химия", 4, "b");
    m_c = addEdition("Без категория", 0, "c");
    StudentRepository students;
    for (const QString &e : {"ivan@trakia-uni.bg", "maria@trakia-uni.bg", "petar@trakia-uni.bg"})
        QVERIFY(students.recordLogin(e, {}, nullptr));
    for (const StudentField &f : students.fields())
        if (f.label == "Курс")
            m_course = f.id;
    QVERIFY(m_course > 0);
    // Иван и Мария - 1 курс, Петър - 2 курс (останалите полета не са нужни тук).
    QSqlQuery q;
    for (auto [email, course] : {std::pair{"ivan@trakia-uni.bg", "1"}, {"maria@trakia-uni.bg", "1"},
                                 {"petar@trakia-uni.bg", "2"}}) {
        q.prepare("INSERT INTO student_values VALUES (?, ?, ?)");
        q.addBindValue(email);
        q.addBindValue(m_course);
        q.addBindValue(course);
        QVERIFY(q.exec());
    }
}

void TestReadingStats::recordSession_validation()
{
    ReadingStats stats;
    QString error;
    QVERIFY2(stats.recordSession("IVAN@trakia-uni.bg", m_a, at("2026-12-01T10:00:00"), 30, &error), qPrintable(error));
    QVERIFY(!stats.recordSession("nobody@trakia-uni.bg", m_a, at("2026-12-01T10:00:00"), 30, &error));
    QVERIFY(!stats.recordSession("ivan@trakia-uni.bg", 9999, at("2026-12-01T10:00:00"), 30, &error));
    QVERIFY(!stats.recordSession("ivan@trakia-uni.bg", m_a, at("2026-12-01T10:00:00"), -1, &error));
    QVERIFY(!stats.recordSession("ivan@trakia-uni.bg", m_a, at("2026-12-01T10:00:00"), 1441, &error));
    QVERIFY(!stats.recordSession("ivan@trakia-uni.bg", m_a, QDateTime(), 5, &error));
    QVERIFY(!stats.recordSession("ivan@trakia-uni.bg", m_a, QDateTime::currentDateTime().addDays(1), 5, &error));
    QCOMPARE(stats.summary({})->sessions, 1);
}

void TestReadingStats::emptyDatabase()
{
    ReadingStats stats;
    const auto s = stats.summary({});
    QVERIFY(s);
    QCOMPARE(s->sessions, 0);
    QCOMPARE(s->minutes, 0);
    QVERIFY(stats.topEditions({}, 10).isEmpty());
    QCOMPARE(stats.byWeekday({}), QList<int>(7, 0));
    QCOMPARE(stats.byHour({}), QList<int>(24, 0));
}

void TestReadingStats::summaryCountsDistinct()
{
    ReadingStats stats;
    QVERIFY(stats.recordSession("ivan@trakia-uni.bg", m_a, at("2026-12-01T10:00:00"), 30, nullptr));
    QVERIFY(stats.recordSession("ivan@trakia-uni.bg", m_a, at("2026-12-02T10:00:00"), 15, nullptr));
    QVERIFY(stats.recordSession("maria@trakia-uni.bg", m_b, at("2026-12-02T11:00:00"), 5, nullptr));
    const StatsSummary s = *stats.summary({});
    QCOMPARE(s.sessions, 3);
    QCOMPARE(s.students, 2);
    QCOMPARE(s.editions, 2);
    QCOMPARE(s.minutes, 50);
}

void TestReadingStats::topEditionsOrder()
{
    ReadingStats stats;
    // Б: 2 четения от 2 студенти; А: 2 четения от 1 студент, но повече време; В: 1.
    QVERIFY(stats.recordSession("ivan@trakia-uni.bg", m_b, at("2026-12-01T09:00:00"), 5, nullptr));
    QVERIFY(stats.recordSession("maria@trakia-uni.bg", m_b, at("2026-12-01T09:00:00"), 5, nullptr));
    QVERIFY(stats.recordSession("ivan@trakia-uni.bg", m_a, at("2026-12-01T10:00:00"), 30, nullptr));
    QVERIFY(stats.recordSession("ivan@trakia-uni.bg", m_a, at("2026-12-01T12:00:00"), 30, nullptr));
    QVERIFY(stats.recordSession("petar@trakia-uni.bg", m_c, at("2026-12-01T12:00:00"), 300, nullptr));
    const QList<StatsRow> top = stats.topEditions({}, 10);
    QCOMPARE(top.size(), 3);
    QCOMPARE(top[0].name, QStringLiteral("Под игото")); // равен брой четения -> повече време
    QCOMPARE(top[0].sessions, 2);
    QCOMPARE(top[0].students, 1);
    QCOMPARE(top[0].minutes, 60);
    QCOMPARE(top[0].category, QStringLiteral("Художествена литература"));
    QCOMPARE(top[1].name, QStringLiteral("Химия"));
    QCOMPARE(top[1].students, 2);
    QCOMPARE(top[2].name, QStringLiteral("Без категория"));
    QVERIFY(top[2].category.isEmpty());
}

void TestReadingStats::topEditionsLimit()
{
    ReadingStats stats;
    for (int id : {m_a, m_b, m_c})
        QVERIFY(stats.recordSession("ivan@trakia-uni.bg", id, at("2026-12-01T10:00:00"), 1, nullptr));
    QCOMPARE(stats.topEditions({}, 2).size(), 2);
    QCOMPARE(stats.topEditions({}, 0).size(), 3); // 0 = без ограничение
}

void TestReadingStats::categoriesIncludeUncategorized()
{
    ReadingStats stats;
    QVERIFY(stats.recordSession("ivan@trakia-uni.bg", m_c, at("2026-12-01T10:00:00"), 1, nullptr));
    QVERIFY(stats.recordSession("maria@trakia-uni.bg", m_c, at("2026-12-01T10:00:00"), 1, nullptr));
    QVERIFY(stats.recordSession("ivan@trakia-uni.bg", m_a, at("2026-12-01T10:00:00"), 1, nullptr));
    const QList<StatsRow> cats = stats.categories({});
    QCOMPARE(cats.size(), 2);
    QCOMPARE(cats[0].name, QStringLiteral("(без категория)"));
    QCOMPARE(cats[0].sessions, 2);
    QCOMPARE(cats[1].name, QStringLiteral("Художествена литература"));
}

void TestReadingStats::periodFilterIncludesLastDay()
{
    ReadingStats stats;
    QVERIFY(stats.recordSession("ivan@trakia-uni.bg", m_a, at("2026-11-30T23:59:00"), 1, nullptr));
    QVERIFY(stats.recordSession("ivan@trakia-uni.bg", m_a, at("2026-12-01T00:00:00"), 1, nullptr));
    QVERIFY(stats.recordSession("ivan@trakia-uni.bg", m_a, at("2026-12-05T23:59:59"), 1, nullptr));
    QVERIFY(stats.recordSession("ivan@trakia-uni.bg", m_a, at("2026-12-06T00:00:00"), 1, nullptr));
    StatsFilter f;
    f.from = QDate(2026, 12, 1);
    f.to = QDate(2026, 12, 5);
    QCOMPARE(stats.summary(f)->sessions, 2); // 1 и 5 декември включително
    f.to = QDate();
    QCOMPARE(stats.summary(f)->sessions, 3); // без край
}

void TestReadingStats::groupFilterUsesProfile()
{
    ReadingStats stats;
    QVERIFY(stats.recordSession("ivan@trakia-uni.bg", m_a, at("2026-12-01T10:00:00"), 10, nullptr));
    QVERIFY(stats.recordSession("maria@trakia-uni.bg", m_b, at("2026-12-01T10:00:00"), 10, nullptr));
    QVERIFY(stats.recordSession("petar@trakia-uni.bg", m_b, at("2026-12-01T10:00:00"), 10, nullptr));
    StatsFilter f;
    f.profile[m_course] = "1";
    QCOMPARE(stats.summary(f)->students, 2);
    f.profile[m_course] = "2";
    const QList<StatsRow> top = stats.topEditions(f, 10);
    QCOMPARE(top.size(), 1);
    QCOMPARE(top[0].name, QStringLiteral("Химия"));
    f.profile[m_course] = "1' OR '1'='1"; // стойността е параметър, не част от заявката
    QCOMPARE(stats.summary(f)->sessions, 0);
}

void TestReadingStats::groupFilterCombinesFields()
{
    // Иван: 1 курс, редовна; Мария: 1 курс, задочна; Петър: 2 курс, редовна.
    int form = 0;
    for (const StudentField &field : StudentRepository().fields())
        if (field.label == "Форма на обучение")
            form = field.id;
    QVERIFY(form > 0);
    QSqlQuery q;
    for (auto [email, value] : {std::pair{"ivan@trakia-uni.bg", "Редовна"}, {"maria@trakia-uni.bg", "Задочна"},
                                {"petar@trakia-uni.bg", "Редовна"}}) {
        q.prepare("INSERT INTO student_values VALUES (?, ?, ?)");
        q.addBindValue(email);
        q.addBindValue(form);
        q.addBindValue(value);
        QVERIFY(q.exec());
    }
    ReadingStats stats;
    for (const QString &e : {"ivan@trakia-uni.bg", "maria@trakia-uni.bg", "petar@trakia-uni.bg"})
        QVERIFY(stats.recordSession(e, m_a, at("2026-12-01T10:00:00"), 10, nullptr));
    StatsFilter f;
    f.profile[form] = "Редовна";
    QCOMPARE(stats.summary(f)->students, 2);     // Иван и Петър
    f.profile[m_course] = "1";
    QCOMPARE(stats.summary(f)->students, 1);     // само Иван: 1 курс И редовна
    QCOMPARE(stats.summary(f)->sessions, 1);     // без повторени редове от двата JOIN-а
    f.profile[m_course] = "3";
    QCOMPARE(stats.summary(f)->students, 0);
}

void TestReadingStats::weekdayAndHour()
{
    ReadingStats stats;
    // 2026-12-07 е понеделник, 2026-12-13 - неделя.
    QVERIFY(stats.recordSession("ivan@trakia-uni.bg", m_a, at("2026-12-07T08:15:00"), 1, nullptr));
    QVERIFY(stats.recordSession("ivan@trakia-uni.bg", m_a, at("2026-12-07T08:45:00"), 1, nullptr));
    QVERIFY(stats.recordSession("ivan@trakia-uni.bg", m_a, at("2026-12-13T23:30:00"), 1, nullptr));
    const QList<int> days = stats.byWeekday({});
    QCOMPARE(days, (QList<int>{2, 0, 0, 0, 0, 0, 1}));
    const QList<int> hours = stats.byHour({});
    QCOMPARE(hours.size(), 24);
    QCOMPARE(hours[8], 2);
    QCOMPARE(hours[23], 1);
    QCOMPARE(hours[0], 0);
}

void TestReadingStats::deletingStudentRemovesSessions()
{
    ReadingStats stats;
    QVERIFY(stats.recordSession("ivan@trakia-uni.bg", m_a, at("2026-12-01T10:00:00"), 1, nullptr));
    QVERIFY(stats.recordSession("maria@trakia-uni.bg", m_a, at("2026-12-01T10:00:00"), 1, nullptr));
    QVERIFY(StudentRepository().removeStudent("ivan@trakia-uni.bg", nullptr));
    QCOMPARE(stats.summary({})->sessions, 1);
}

void TestReadingStats::formatMinutes()
{
    QCOMPARE(ReadingStats::formatMinutes(0), QStringLiteral("0 мин"));
    QCOMPARE(ReadingStats::formatMinutes(59), QStringLiteral("59 мин"));
    QCOMPARE(ReadingStats::formatMinutes(60), QStringLiteral("1 ч 00 мин"));
    QCOMPARE(ReadingStats::formatMinutes(185), QStringLiteral("3 ч 05 мин"));
}

QTEST_GUILESS_MAIN(TestReadingStats)
#include "tst_readingstats.moc"
