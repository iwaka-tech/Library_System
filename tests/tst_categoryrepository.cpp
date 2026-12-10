// Тестове за CategoryRepository: началните категории от schema.sql
// и подреждането по име.

#include "categoryrepository.h"
#include "database.h"

#include <QSqlQuery>
#include <QtTest>

class TestCategoryRepository : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void seedCategoriesExist();
    void sortedByName();
    void eachCategoryHasId();

private:
    static QStringList names(const QList<Category> &categories);
};

QStringList TestCategoryRepository::names(const QList<Category> &categories)
{
    QStringList result;
    for (const Category &category : categories)
        result << category.name;
    return result;
}

void TestCategoryRepository::init()
{
    QString error;
    QVERIFY2(Database::open(QStringLiteral(":memory:"), &error), qPrintable(error));
}

void TestCategoryRepository::cleanup()
{
    Database::close();
}

void TestCategoryRepository::seedCategoriesExist()
{
    // Новата база идва с готови категории (INSERT OR IGNORE в schema.sql),
    // за да може библиотекарят да започне работа веднага.
    QString error;
    const QStringList all = names(CategoryRepository().all(&error));
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(all.size(), 6);
    QVERIFY(all.contains(QStringLiteral("Художествена литература")));
    QVERIFY(all.contains(QStringLiteral("Периодика")));
}

void TestCategoryRepository::sortedByName()
{
    QSqlQuery query;
    QVERIFY(query.exec(QStringLiteral("INSERT INTO categories (name) VALUES ('Атласи'), ('Юридическа литература')")));

    const QStringList all = names(CategoryRepository().all());
    QCOMPARE(all.first(), QStringLiteral("Атласи"));
    QCOMPARE(all.last(), QStringLiteral("Юридическа литература"));

    QStringList sorted = all;
    std::sort(sorted.begin(), sorted.end(),
              [](const QString &a, const QString &b) { return QString::localeAwareCompare(a, b) < 0; });
    QCOMPARE(all, sorted);
}

void TestCategoryRepository::eachCategoryHasId()
{
    for (const Category &category : CategoryRepository().all())
        QVERIFY2(category.id > 0, qPrintable(category.name));
}

QTEST_GUILESS_MAIN(TestCategoryRepository)
#include "tst_categoryrepository.moc"
