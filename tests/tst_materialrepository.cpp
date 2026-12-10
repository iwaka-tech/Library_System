// Тестове за MaterialRepository: проверка на данните (validate),
// запис, редакция, изтриване и търсене.

#include "database.h"
#include "materialrepository.h"

#include <QDate>
#include <QSqlQuery>
#include <QtTest>

class TestMaterialRepository : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    // --- validate(): тези тестове минават, когато напишеш validate() ---
    void validate_acceptsValidMaterial();
    void validate_acceptsUnknownYear();
    void validate_rejectsEmptyInventoryNo();
    void validate_rejectsBlankTitle();
    void validate_rejectsUnknownType();
    void validate_rejectsFutureYear();
    void validate_rejectsTooOldYear();
    void validate_acceptsValidIsbnWithDashes();
    void validate_rejectsInvalidIsbn();

    // --- запис в базата ---
    void insertAssignsId();
    void insertRejectsDuplicateInventoryNo();
    void insertStoresEmptyAuthorAsNull();
    void updateChangesFields();
    void updateAllowsSameInventoryNo();
    void removeWithoutLoans();
    void removeWithLoansIsRejected();
    void insertStoresIsbnWithoutDashes();

    // --- отписване (ФИ-12, БП-8) ---
    void writeOffAvailableMaterial();
    void cannotWriteOffBorrowedMaterial();
    void restoreWrittenOffMaterial();
    void setStatusRejectsUnknownStatus();

    // --- търсене ---
    void searchIsCaseInsensitiveForCyrillic();
    void searchByAuthor();
    void searchByInventoryNo();
    void searchByIsbnWithDashes();
    void searchByCategory();
    void searchByStatus();
    void searchWrittenOff();

    // --- намиране по номер и негативни сценарии ---
    void findByInventoryNoTrimsInput();
    void findByInventoryNoUnknownIsEmpty();
    void updateRejectsDuplicateInventoryNo();
    void updateUnknownIdIsRejected();
    void setStatusUnknownIdIsRejected();
    void damagedDatabaseGivesErrorNotCrash();

    // --- сигурност (НФИ-3) ---
    void sqlInjectionIsStoredAsPlainText();

private:
    static Material validMaterial();
    int insertOrFail(Material m);
    void lendMaterial(int materialId);

    MaterialRepository m_repo;
};

// ---------------------------------------------------------------------

Material TestMaterialRepository::validMaterial()
{
    Material m;
    m.inventoryNo = QStringLiteral("INV-1");
    m.type = MaterialType::Book;
    m.title = QStringLiteral("Под игото");
    m.author = QStringLiteral("Иван Вазов");
    m.year = 1894;
    return m;
}

int TestMaterialRepository::insertOrFail(Material m)
{
    QString error;
    if (!m_repo.insert(m, &error))
        qWarning() << "insert failed:" << error;
    return m.id;
}

// Създава читател и активно (невърнато) заемане на материала.
void TestMaterialRepository::lendMaterial(int materialId)
{
    QSqlQuery query;
    query.exec(QStringLiteral(
        "INSERT OR IGNORE INTO readers(id, reader_no, first_name, last_name) VALUES (1, 'R-1', 'Мария', 'Петрова')"));
    query.prepare(QStringLiteral(
        "INSERT INTO loans(material_id, reader_id, loan_date, due_date) VALUES (?, 1, '2026-12-01', '2026-12-31')"));
    query.addBindValue(materialId);
    QVERIFY(query.exec());
}

void TestMaterialRepository::init()
{
    QString error;
    QVERIFY2(Database::open(QStringLiteral(":memory:"), &error), qPrintable(error));
}

void TestMaterialRepository::cleanup()
{
    Database::close();
}

// --- validate() ------------------------------------------------------

void TestMaterialRepository::validate_acceptsValidMaterial()
{
    QString error;
    QVERIFY2(MaterialRepository::validate(validMaterial(), &error), qPrintable(error));
}

void TestMaterialRepository::validate_acceptsUnknownYear()
{
    Material m = validMaterial();
    m.year = 0; // неизвестна година е позволена
    QString error;
    QVERIFY2(MaterialRepository::validate(m, &error), qPrintable(error));
}

void TestMaterialRepository::validate_rejectsEmptyInventoryNo()
{
    Material m = validMaterial();
    m.inventoryNo = QStringLiteral("   ");
    QString error;
    QVERIFY(!MaterialRepository::validate(m, &error));
    QVERIFY2(!error.isEmpty(), "При грешка трябва да има съобщение");
}

void TestMaterialRepository::validate_rejectsBlankTitle()
{
    Material m = validMaterial();
    m.title = QString();
    QString error;
    QVERIFY(!MaterialRepository::validate(m, &error));
    QVERIFY2(!error.isEmpty(), "При грешка трябва да има съобщение");
}

void TestMaterialRepository::validate_rejectsUnknownType()
{
    Material m = validMaterial();
    m.type = QStringLiteral("dvd");
    QString error;
    QVERIFY(!MaterialRepository::validate(m, &error));
    QVERIFY2(!error.isEmpty(), "При грешка трябва да има съобщение");
}

void TestMaterialRepository::validate_rejectsFutureYear()
{
    Material m = validMaterial();
    m.year = QDate::currentDate().year() + 1;
    QString error;
    QVERIFY(!MaterialRepository::validate(m, &error));
    QVERIFY2(!error.isEmpty(), "При грешка трябва да има съобщение");
}

void TestMaterialRepository::validate_rejectsTooOldYear()
{
    Material m = validMaterial();
    m.year = 1449;
    QString error;
    QVERIFY(!MaterialRepository::validate(m, &error));
    QVERIFY2(!error.isEmpty(), "При грешка трябва да има съобщение");
}

void TestMaterialRepository::validate_acceptsValidIsbnWithDashes()
{
    Material m = validMaterial();
    m.isbn = QStringLiteral("978-0-306-40615-7");
    QString error;
    QVERIFY2(MaterialRepository::validate(m, &error), qPrintable(error));
}

void TestMaterialRepository::validate_rejectsInvalidIsbn()
{
    Material m = validMaterial();
    m.isbn = QStringLiteral("978-0-306-40615-8"); // грешна контролна цифра
    QString error;
    QVERIFY(!MaterialRepository::validate(m, &error));
    QVERIFY2(!error.isEmpty(), "При грешка трябва да има съобщение");
}

// --- запис -----------------------------------------------------------

void TestMaterialRepository::insertAssignsId()
{
    Material m = validMaterial();
    QString error;
    QVERIFY2(m_repo.insert(m, &error), qPrintable(error));
    QVERIFY(m.id > 0);

    const std::optional<Material> loaded = m_repo.findById(m.id);
    QVERIFY(loaded.has_value());
    QCOMPARE(loaded->title, QStringLiteral("Под игото"));
    QCOMPARE(loaded->year, 1894);
}

void TestMaterialRepository::insertRejectsDuplicateInventoryNo()
{
    QVERIFY(insertOrFail(validMaterial()) > 0);

    Material duplicate = validMaterial();
    duplicate.title = QStringLiteral("Друга книга");
    QString error;
    QVERIFY(!m_repo.insert(duplicate, &error));
    QVERIFY(error.contains(QStringLiteral("INV-1")));
}

void TestMaterialRepository::insertStoresEmptyAuthorAsNull()
{
    Material m = validMaterial();
    m.author = QStringLiteral("  ");
    const int id = insertOrFail(m);

    QSqlQuery query;
    query.prepare(QStringLiteral("SELECT author IS NULL FROM materials WHERE id = ?"));
    query.addBindValue(id);
    QVERIFY(query.exec() && query.next());
    QCOMPARE(query.value(0).toInt(), 1);
}

void TestMaterialRepository::updateChangesFields()
{
    Material m = validMaterial();
    m.id = insertOrFail(m);
    m.title = QStringLiteral("Под игото (ново издание)");
    m.location = QStringLiteral("Зала 1");

    QString error;
    QVERIFY2(m_repo.update(m, &error), qPrintable(error));
    const std::optional<Material> loaded = m_repo.findById(m.id);
    QCOMPARE(loaded->title, m.title);
    QCOMPARE(loaded->location, QStringLiteral("Зала 1"));
}

void TestMaterialRepository::updateAllowsSameInventoryNo()
{
    // Редакция на материал, без да се сменя номерът му, не е "дублиране".
    Material m = validMaterial();
    m.id = insertOrFail(m);
    QString error;
    QVERIFY2(m_repo.update(m, &error), qPrintable(error));
}

void TestMaterialRepository::removeWithoutLoans()
{
    const int id = insertOrFail(validMaterial());
    QString error;
    QVERIFY2(m_repo.remove(id, &error), qPrintable(error));
    QVERIFY(!m_repo.findById(id).has_value());
}

void TestMaterialRepository::removeWithLoansIsRejected()
{
    const int id = insertOrFail(validMaterial());
    lendMaterial(id);
    QString error;
    QVERIFY(!m_repo.remove(id, &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(m_repo.findById(id).has_value());
}

void TestMaterialRepository::insertStoresIsbnWithoutDashes()
{
    Material m = validMaterial();
    m.isbn = QStringLiteral("978-0-306-40615-7");
    const int id = insertOrFail(m);
    QCOMPARE(m_repo.findById(id)->isbn, QStringLiteral("9780306406157"));
}

// --- отписване -------------------------------------------------------

void TestMaterialRepository::writeOffAvailableMaterial()
{
    const int id = insertOrFail(validMaterial());
    QCOMPARE(m_repo.findById(id)->status, MaterialStatus::Active); // нов = в наличност

    QString error;
    QVERIFY2(m_repo.setStatus(id, MaterialStatus::Lost, &error), qPrintable(error));
    QCOMPARE(m_repo.findById(id)->status, MaterialStatus::Lost);
}

void TestMaterialRepository::cannotWriteOffBorrowedMaterial()
{
    const int id = insertOrFail(validMaterial());
    lendMaterial(id);

    QString error;
    QVERIFY(!m_repo.setStatus(id, MaterialStatus::WrittenOff, &error));
    QVERIFY(!error.isEmpty());
    QCOMPARE(m_repo.findById(id)->status, MaterialStatus::Active);
}

void TestMaterialRepository::restoreWrittenOffMaterial()
{
    // Изгубена книга е намерена - връща се в наличност.
    const int id = insertOrFail(validMaterial());
    QString error;
    QVERIFY(m_repo.setStatus(id, MaterialStatus::Lost, &error));
    QVERIFY2(m_repo.setStatus(id, MaterialStatus::Active, &error), qPrintable(error));
    QCOMPARE(m_repo.findById(id)->status, MaterialStatus::Active);
}

void TestMaterialRepository::setStatusRejectsUnknownStatus()
{
    const int id = insertOrFail(validMaterial());
    QString error;
    QVERIFY(!m_repo.setStatus(id, QStringLiteral("stolen"), &error));
    QVERIFY(!error.isEmpty());
}

// --- търсене ---------------------------------------------------------

void TestMaterialRepository::searchIsCaseInsensitiveForCyrillic()
{
    insertOrFail(validMaterial());

    MaterialFilter filter;
    filter.text = QStringLiteral("ПОД ИГ"); // главни букви, част от заглавието
    QCOMPARE(m_repo.search(filter).size(), 1);

    filter.text = QStringLiteral("несъществуващо");
    QCOMPARE(m_repo.search(filter).size(), 0);
}

void TestMaterialRepository::searchByAuthor()
{
    insertOrFail(validMaterial());
    MaterialFilter filter;
    filter.text = QStringLiteral("вазов");
    QCOMPARE(m_repo.search(filter).size(), 1);
}

void TestMaterialRepository::searchByInventoryNo()
{
    insertOrFail(validMaterial()); // INV-1
    MaterialFilter filter;
    filter.text = QStringLiteral("inv-1");
    QCOMPARE(m_repo.search(filter).size(), 1);
}

void TestMaterialRepository::searchByIsbnWithDashes()
{
    Material m = validMaterial();
    m.isbn = QStringLiteral("9780306406157"); // записан без тирета
    insertOrFail(m);

    MaterialFilter filter;
    filter.text = QStringLiteral("978-0-306"); // търсен с тирета
    QCOMPARE(m_repo.search(filter).size(), 1);
}

void TestMaterialRepository::searchByCategory()
{
    QSqlQuery query(QStringLiteral("SELECT id FROM categories WHERE name = 'Учебници'"));
    QVERIFY(query.next());
    const int textbooks = query.value(0).toInt();

    Material novel = validMaterial(); // без категория
    insertOrFail(novel);
    Material textbook = validMaterial();
    textbook.inventoryNo = QStringLiteral("INV-2");
    textbook.title = QStringLiteral("Математика 10. клас");
    textbook.categoryId = textbooks;
    insertOrFail(textbook);

    MaterialFilter filter;
    filter.categoryId = textbooks;
    const QList<MaterialListItem> result = m_repo.search(filter);
    QCOMPARE(result.size(), 1);
    QCOMPARE(result.first().material.title, textbook.title);
    QCOMPARE(result.first().categoryName, QStringLiteral("Учебници"));
}

void TestMaterialRepository::searchByStatus()
{
    const int borrowedId = insertOrFail(validMaterial());
    Material free = validMaterial();
    free.inventoryNo = QStringLiteral("INV-2");
    insertOrFail(free);
    lendMaterial(borrowedId);

    MaterialFilter filter;
    filter.status = MaterialFilter::Status::Borrowed;
    QList<MaterialListItem> result = m_repo.search(filter);
    QCOMPARE(result.size(), 1);
    QCOMPARE(result.first().material.id, borrowedId);
    QVERIFY(result.first().borrowed);

    filter.status = MaterialFilter::Status::Available;
    result = m_repo.search(filter);
    QCOMPARE(result.size(), 1);
    QVERIFY(!result.first().borrowed);

    filter.status = MaterialFilter::Status::Any;
    QCOMPARE(m_repo.search(filter).size(), 2);
}

void TestMaterialRepository::searchWrittenOff()
{
    const int lostId = insertOrFail(validMaterial());
    Material other = validMaterial();
    other.inventoryNo = QStringLiteral("INV-2");
    insertOrFail(other);
    QString error;
    QVERIFY(m_repo.setStatus(lostId, MaterialStatus::Lost, &error));

    MaterialFilter filter;
    filter.status = MaterialFilter::Status::WrittenOff;
    QList<MaterialListItem> result = m_repo.search(filter);
    QCOMPARE(result.size(), 1);
    QCOMPARE(result.first().material.id, lostId);

    // Отписаният материал не е "свободен" - не може да се заеме.
    filter.status = MaterialFilter::Status::Available;
    result = m_repo.search(filter);
    QCOMPARE(result.size(), 1);
    QVERIFY(result.first().material.id != lostId);
}


// --- намиране по номер и негативни сценарии ----------------------------

void TestMaterialRepository::findByInventoryNoTrimsInput()
{
    // Бързото заемане (ФИ-15) търси по номера, както е написан или сканиран -
    // интервали около него не трябва да пречат.
    const int id = insertOrFail(validMaterial());
    const std::optional<Material> found = m_repo.findByInventoryNo(QStringLiteral("  INV-1 "));
    QVERIFY(found.has_value());
    QCOMPARE(found->id, id);
    QCOMPARE(found->title, QStringLiteral("Под игото"));
}

void TestMaterialRepository::findByInventoryNoUnknownIsEmpty()
{
    insertOrFail(validMaterial());
    QVERIFY(!m_repo.findByInventoryNo(QStringLiteral("INV-999")).has_value());
    QVERIFY(!m_repo.findByInventoryNo(QString()).has_value());
}

void TestMaterialRepository::updateRejectsDuplicateInventoryNo()
{
    // БП-6 и при редакция: не може да "вземеш" номера на друг материал.
    insertOrFail(validMaterial()); // INV-1
    Material other = validMaterial();
    other.inventoryNo = QStringLiteral("INV-2");
    other.id = insertOrFail(other);

    other.inventoryNo = QStringLiteral(" INV-1 ");
    QString error;
    QVERIFY(!m_repo.update(other, &error));
    QVERIFY2(error.contains(QStringLiteral("INV-1")), qPrintable(error));
    QCOMPARE(m_repo.findById(other.id)->inventoryNo, QStringLiteral("INV-2"));
}

void TestMaterialRepository::updateUnknownIdIsRejected()
{
    Material ghost = validMaterial();
    ghost.id = 999; // напр. изтрит междувременно
    QString error;
    QVERIFY(!m_repo.update(ghost, &error));
    QVERIFY2(error.contains(QStringLiteral("не съществува")), qPrintable(error));
}

void TestMaterialRepository::setStatusUnknownIdIsRejected()
{
    QString error;
    QVERIFY(!m_repo.setStatus(999, MaterialStatus::Lost, &error));
    QVERIFY2(error.contains(QStringLiteral("не съществува")), qPrintable(error));
}

void TestMaterialRepository::damagedDatabaseGivesErrorNotCrash()
{
    // Негативен сценарий: повредена база (липсва таблица). Очакваме
    // съобщение за грешка, а не срив или "празен" резултат без обяснение.
    insertOrFail(validMaterial());
    QSqlQuery query;
    QVERIFY(query.exec(QStringLiteral("DROP TABLE loans")));

    QString error;
    QVERIFY(m_repo.search(MaterialFilter{}, &error).isEmpty());
    QVERIFY(!error.isEmpty());
}


// --- сигурност (НФИ-3) -------------------------------------------------

void TestMaterialRepository::sqlInjectionIsStoredAsPlainText()
{
    // Класическа SQL injection: ако заявката се сглобяваше с конкатенация,
    // този "текст" щеше да затвори кавичката и да изтрие таблицата.
    // С addBindValue() стойността НИКОГА не става част от SQL кода.
    const QString attack = QStringLiteral("Robert'); DROP TABLE materials; --");
    Material m = validMaterial();
    m.title = attack;
    m.author = QStringLiteral("O'Брайън \"Кавички\"");
    const int id = insertOrFail(m);
    QVERIFY(id > 0);

    // Записано е буквално, таблицата е непокътната.
    const std::optional<Material> stored = m_repo.findById(id);
    QVERIFY(stored.has_value());
    QCOMPARE(stored->title, attack);
    QCOMPARE(stored->author, m.author);

    // Търсенето със същия текст също не изпълнява нищо - просто го намира.
    MaterialFilter filter;
    filter.text = attack;
    QCOMPARE(m_repo.search(filter).size(), 1);
    filter.text = QStringLiteral("' OR '1'='1");
    QCOMPARE(m_repo.search(filter).size(), 0);
}

QTEST_GUILESS_MAIN(TestMaterialRepository)
#include "tst_materialrepository.moc"
