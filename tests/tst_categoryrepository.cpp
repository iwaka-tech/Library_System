// Тестове за CategoryRepository: началните категории (seed.sql),
// подреждане, добавяне, преименуване и изтриване.

#include "categoryrepository.h"
#include "database.h"
#include "materialrepository.h"

#include <QSqlQuery>
#include <QTemporaryDir>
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

    // --- управление (ФИ-2) ---
    void countsMaterialsIncludingEmptyCategories();
    void insertTrimsName();
    void invalidNameIsRejected_data();
    void invalidNameIsRejected();
    void renameKeepsMaterials();
    void renameCanChangeOnlyCase();
    void renameToExistingIsRejected();
    void removeEmptyCategory();
    void removeWithMaterialsIsRejected();
    void unknownIdIsRejected();
    void deletedSeedDoesNotComeBack();

private:
    static int idOf(const QString &name);
    static int addMaterial(int categoryId);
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
    // Новата база идва с готови категории (sql/seed.sql),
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

// --- управление (ФИ-2) ---------------------------------------------------

int TestCategoryRepository::idOf(const QString &name)
{
    for (const Category &category : CategoryRepository().all())
        if (category.name == name)
            return category.id;
    return 0;
}

int TestCategoryRepository::addMaterial(int categoryId)
{
    Material m;
    m.inventoryNo = QStringLiteral("INV-1");
    m.type = MaterialType::Book;
    m.title = QStringLiteral("Алгебра");
    m.categoryId = categoryId;
    QString error;
    if (!MaterialRepository().insert(m, &error))
        qWarning() << "insert failed:" << error;
    return m.id;
}

void TestCategoryRepository::countsMaterialsIncludingEmptyCategories()
{
    addMaterial(idOf(QStringLiteral("Учебници")));
    const QList<CategoryListItem> items = CategoryRepository().allWithCounts();
    QCOMPARE(items.size(), 6);
    for (const CategoryListItem &item : items)
        QCOMPARE(item.materialCount, item.category.name == QStringLiteral("Учебници") ? 1 : 0);
}

void TestCategoryRepository::insertTrimsName()
{
    Category category{0, QStringLiteral("  Комикси   и манга ")};
    QString error;
    QVERIFY2(CategoryRepository().insert(category, &error), qPrintable(error));
    QVERIFY(category.id > 0);
    QCOMPARE(idOf(QStringLiteral("Комикси и манга")), category.id);
}

void TestCategoryRepository::invalidNameIsRejected_data()
{
    QTest::addColumn<QString>("name");
    QTest::newRow("празно") << QString();
    QTest::newRow("интервали") << QStringLiteral("   ");
    QTest::newRow("повторено") << QStringLiteral("Учебници");
    QTest::newRow("други главни букви") << QStringLiteral("уЧЕБНИЦИ");
    QTest::newRow("с интервали") << QStringLiteral(" Учебници ");
}

void TestCategoryRepository::invalidNameIsRejected()
{
    QFETCH(QString, name);
    Category category{0, name};
    QString error;
    QVERIFY(!CategoryRepository().insert(category, &error));
    QVERIFY(!error.isEmpty());
    QCOMPARE(CategoryRepository().all().size(), 6);
}

void TestCategoryRepository::renameKeepsMaterials()
{
    const int id = idOf(QStringLiteral("Учебници"));
    const int materialId = addMaterial(id);
    QString error;
    QVERIFY2(CategoryRepository().update({id, QStringLiteral("Учебни помагала")}, &error), qPrintable(error));
    QCOMPARE(idOf(QStringLiteral("Учебни помагала")), id);
    QCOMPARE(MaterialRepository().findById(materialId)->categoryId, id);
}

void TestCategoryRepository::renameCanChangeOnlyCase()
{
    // Категорията не трябва да се сблъска сама със себе си.
    const int id = idOf(QStringLiteral("Учебници"));
    QString error;
    QVERIFY2(CategoryRepository().update({id, QStringLiteral("УЧЕБНИЦИ")}, &error), qPrintable(error));
    QCOMPARE(idOf(QStringLiteral("УЧЕБНИЦИ")), id);
}

void TestCategoryRepository::renameToExistingIsRejected()
{
    const int id = idOf(QStringLiteral("Учебници"));
    QString error;
    QVERIFY(!CategoryRepository().update({id, QStringLiteral("периодика")}, &error));
    QVERIFY2(error.contains(QStringLiteral("Периодика")), qPrintable(error));
    QCOMPARE(idOf(QStringLiteral("Учебници")), id);
}

void TestCategoryRepository::removeEmptyCategory()
{
    QString error;
    QVERIFY2(CategoryRepository().remove(idOf(QStringLiteral("Учебници")), &error), qPrintable(error));
    QCOMPARE(idOf(QStringLiteral("Учебници")), 0);
}

void TestCategoryRepository::removeWithMaterialsIsRejected()
{
    // БП-15. Отписаният материал също пази категорията си.
    const int id = idOf(QStringLiteral("Учебници"));
    const int materialId = addMaterial(id);
    QString error;
    QVERIFY(MaterialRepository().setStatus(materialId, MaterialStatus::Lost, &error));
    QVERIFY(!CategoryRepository().remove(id, &error));
    QVERIFY2(error.contains(QStringLiteral("материали")), qPrintable(error));
    QCOMPARE(idOf(QStringLiteral("Учебници")), id);
}

void TestCategoryRepository::unknownIdIsRejected()
{
    QString error;
    QVERIFY(!CategoryRepository().update({999, QStringLiteral("Нова")}, &error));
    QVERIFY(error.contains(QStringLiteral("не съществува")));
    QVERIFY(!CategoryRepository().remove(999, &error));
}

void TestCategoryRepository::deletedSeedDoesNotComeBack()
{
    // Регресия: началните категории се добавяха при всяко стартиране,
    // така че изтритите и преименуваните "възкръсваха".
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("library.db"));
    QString error;
    QVERIFY2(Database::open(path, &error), qPrintable(error));
    QVERIFY(CategoryRepository().remove(idOf(QStringLiteral("Учебници")), &error));
    QVERIFY(CategoryRepository().update({idOf(QStringLiteral("Периодика")), QStringLiteral("Списания")}, &error));
    const QStringList before = names(CategoryRepository().all());

    QVERIFY2(Database::open(path, &error), qPrintable(error)); // "рестарт"
    const QStringList after = names(CategoryRepository().all());
    Database::close(); // преди QTemporaryDir да изтрие файла
    QCOMPARE(after, before);
    QCOMPARE(after.size(), 5);
}

QTEST_GUILESS_MAIN(TestCategoryRepository)
#include "tst_categoryrepository.moc"
