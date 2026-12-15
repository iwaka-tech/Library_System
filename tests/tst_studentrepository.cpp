// Тестове за студентския профил: полетата на библиотекаря и попълването.

#include "database.h"
#include "studentrepository.h"

#include <QSqlQuery>
#include <QtTest>

class TestStudentRepository : public QObject
{
    Q_OBJECT

private slots:
    void init() { QVERIFY(Database::open(QStringLiteral(":memory:"), nullptr)); }
    void cleanup() { Database::close(); }

    void seedFields();
    void validateField_data();
    void validateField();
    void addEditRemoveField();
    void duplicateLabelIsRejected();
    void moveField();
    void validateValue_data();
    void validateValue();
    void firstLoginCreatesStudent();
    void saveAndCompleteProfile();
    void invalidProfileIsNotSaved();
    void newRequiredFieldMakesProfileIncomplete();
    void removingFieldRemovesValues();
    void removeStudent();

private:
    QHash<int, QString> validValues() const;
    int idOf(const QString &label) const;
};

int TestStudentRepository::idOf(const QString &label) const
{
    for (const StudentField &f : StudentRepository().fields())
        if (f.label == label)
            return f.id;
    return 0;
}

QHash<int, QString> TestStudentRepository::validValues() const
{
    return {{idOf("Факултетен номер"), "2101234567"},
            {idOf("Факултет"), "Стопански факултет"},
            {idOf("Специалност"), "Информатика"},
            {idOf("Курс"), "2"},
            {idOf("Форма на обучение"), "Редовна"}};
}

void TestStudentRepository::seedFields()
{
    const QList<StudentField> fields = StudentRepository().fields();
    QCOMPARE(fields.size(), 6);
    QCOMPARE(fields.first().label, QStringLiteral("Факултетен номер"));
    QVERIFY(fields.first().required);
    QCOMPARE(fields.at(3).options, (QStringList{"1", "2", "3", "4", "5", "6"}));
    QVERIFY(!fields.last().required); // телефонът не е задължителен
    for (const StudentField &f : fields)
        QVERIFY2(StudentRepository::validateField(f, nullptr), qPrintable(f.label));
}

void TestStudentRepository::validateField_data()
{
    QTest::addColumn<QString>("label");
    QTest::addColumn<QString>("kind");
    QTest::addColumn<QStringList>("options");
    QTest::addColumn<bool>("ok");
    QTest::newRow("текст") << "Специалност" << "text" << QStringList() << true;
    QTest::newRow("без име") << " " << "text" << QStringList() << false;
    QTest::newRow("непознат вид") << "X" << "image" << QStringList() << false;
    QTest::newRow("избор с 2") << "Пол" << "choice" << QStringList{"А", "Б"} << true;
    QTest::newRow("избор с 1") << "Пол" << "choice" << QStringList{"А"} << false;
    QTest::newRow("празни редове не се броят") << "X" << "choice" << QStringList{"А", " ", ""} << false;
    QTest::newRow("повторен избор") << "X" << "choice" << QStringList{"Да", "да"} << false;
}

void TestStudentRepository::validateField()
{
    QFETCH(QString, label);
    QFETCH(QString, kind);
    QFETCH(QStringList, options);
    QFETCH(bool, ok);
    StudentField f;
    f.label = label;
    f.kind = kind;
    f.options = options;
    QCOMPARE(StudentRepository::validateField(f, nullptr), ok);
}

void TestStudentRepository::addEditRemoveField()
{
    StudentRepository repo;
    StudentField f;
    f.label = QStringLiteral("  Група  ");
    f.kind = FieldKind::Choice;
    f.options = {"  А ", "Б", ""};
    QString error;
    QVERIFY2(repo.addField(f, &error), qPrintable(error));
    QCOMPARE(repo.fields().last().label, QStringLiteral("Група")); // последно по ред
    QCOMPARE(repo.fields().last().options, (QStringList{"А", "Б"}));
    f.label = QStringLiteral("Учебна група");
    f.kind = FieldKind::Text;
    QVERIFY2(repo.updateField(f, &error), qPrintable(error));
    QVERIFY(repo.fields().last().options.isEmpty()); // текстът няма възможности
    QVERIFY(repo.removeField(f.id, &error));
    QCOMPARE(repo.fields().size(), 6);
    QVERIFY(!repo.removeField(f.id, &error));
    QVERIFY(!repo.updateField(f, &error));
}

void TestStudentRepository::duplicateLabelIsRejected()
{
    StudentRepository repo;
    StudentField f;
    f.label = QStringLiteral("СПЕЦИАЛНОСТ");
    QString error;
    QVERIFY(!repo.addField(f, &error));
    QVERIFY(error.contains(QStringLiteral("Специалност")));
    StudentField existing = repo.fields().first();
    existing.label = QStringLiteral("Курс");
    QVERIFY(!repo.updateField(existing, &error));
}

void TestStudentRepository::moveField()
{
    StudentRepository repo;
    const int phone = idOf("Телефон");
    QVERIFY(repo.moveField(phone, -1, nullptr));
    QCOMPARE(repo.fields().at(4).id, phone);
    QVERIFY(!repo.moveField(repo.fields().first().id, -1, nullptr)); // най-горното не може по-нагоре
    QVERIFY(!repo.moveField(repo.fields().last().id, +1, nullptr));
}

void TestStudentRepository::validateValue_data()
{
    QTest::addColumn<QString>("kind");
    QTest::addColumn<bool>("required");
    QTest::addColumn<QString>("value");
    QTest::addColumn<bool>("ok");
    QTest::newRow("празно незадължително") << "text" << false << "" << true;
    QTest::newRow("празно задължително") << "text" << true << "  " << false;
    QTest::newRow("число") << "number" << true << "2101234567" << true;
    QTest::newRow("число с буква") << "number" << true << "21012A" << false;
    QTest::newRow("телефон") << "phone" << false << "0888 123 456" << true;
    QTest::newRow("телефон +359") << "phone" << false << "+359 88 812 3456" << true;
    QTest::newRow("телефон с букви") << "phone" << false << "088-ABC" << false;
    QTest::newRow("дата") << "date" << true << "2004-05-17" << true;
    QTest::newRow("невалидна дата") << "date" << true << "2004-02-30" << false;
    QTest::newRow("бъдеща дата") << "date" << true << QDate::currentDate().addDays(1).toString(Qt::ISODate) << false;
    QTest::newRow("избор") << "choice" << true << "Б" << true;
    QTest::newRow("избор извън списъка") << "choice" << true << "В" << false;
    QTest::newRow("твърде дълго") << "text" << false << QString(201, 'x') << false;
}

void TestStudentRepository::validateValue()
{
    QFETCH(QString, kind);
    QFETCH(bool, required);
    QFETCH(QString, value);
    QFETCH(bool, ok);
    StudentField f;
    f.label = QStringLiteral("Поле");
    f.kind = kind;
    f.required = required;
    f.options = {"А", "Б"};
    QString error;
    QCOMPARE(StudentRepository::validateValue(f, value, &error), ok);
    QCOMPARE(error.isEmpty(), ok);
}

void TestStudentRepository::firstLoginCreatesStudent()
{
    StudentRepository repo;
    QVERIFY(repo.recordLogin("Ivan@Trakia-Uni.bg", "Иван Петров", nullptr));
    QVERIFY(repo.recordLogin("ivan@trakia-uni.bg", "", nullptr)); // втори вход: името остава
    const QList<Student> all = repo.students();
    QCOMPARE(all.size(), 1);
    QCOMPARE(all.first().email, QStringLiteral("ivan@trakia-uni.bg"));
    QCOMPARE(all.first().name, QStringLiteral("Иван Петров"));
    QVERIFY(all.first().lastLogin.isValid());
    QVERIFY(!repo.isProfileComplete("ivan@trakia-uni.bg"));
    QVERIFY(!repo.isProfileComplete("nobody@trakia-uni.bg"));
}

void TestStudentRepository::saveAndCompleteProfile()
{
    StudentRepository repo;
    QVERIFY(repo.recordLogin("ivan@trakia-uni.bg", {}, nullptr));
    QString error;
    QVERIFY2(repo.saveProfile("ivan@trakia-uni.bg", validValues(), &error), qPrintable(error));
    QVERIFY(repo.isProfileComplete("IVAN@trakia-uni.bg"));
    QCOMPARE(repo.student("ivan@trakia-uni.bg")->values.value(idOf("Специалност")), QStringLiteral("Информатика"));
    // Повторно записване заменя стойностите, не ги дублира.
    QHash<int, QString> v = validValues();
    v[idOf("Курс")] = "3";
    QVERIFY(repo.saveProfile("ivan@trakia-uni.bg", v, &error));
    QCOMPARE(repo.student("ivan@trakia-uni.bg")->values.value(idOf("Курс")), QStringLiteral("3"));
    QCOMPARE(repo.student("ivan@trakia-uni.bg")->values.size(), 5);
}

void TestStudentRepository::invalidProfileIsNotSaved()
{
    StudentRepository repo;
    QVERIFY(repo.recordLogin("ivan@trakia-uni.bg", {}, nullptr));
    QVERIFY(repo.saveProfile("ivan@trakia-uni.bg", validValues(), nullptr));
    QHash<int, QString> bad = validValues();
    bad[idOf("Курс")] = "9";
    QString error;
    QVERIFY(!repo.saveProfile("ivan@trakia-uni.bg", bad, &error));
    QVERIFY(error.contains(QStringLiteral("Курс")));
    QCOMPARE(repo.student("ivan@trakia-uni.bg")->values.value(idOf("Курс")), QStringLiteral("2")); // старото остава
}

void TestStudentRepository::newRequiredFieldMakesProfileIncomplete()
{
    StudentRepository repo;
    QVERIFY(repo.recordLogin("ivan@trakia-uni.bg", {}, nullptr));
    QVERIFY(repo.saveProfile("ivan@trakia-uni.bg", validValues(), nullptr));
    StudentField f;
    f.label = QStringLiteral("Дата на раждане");
    f.kind = FieldKind::Date;
    f.required = true;
    QVERIFY(repo.addField(f, nullptr));
    QVERIFY(!repo.isProfileComplete("ivan@trakia-uni.bg"));
}

void TestStudentRepository::removingFieldRemovesValues()
{
    StudentRepository repo;
    QVERIFY(repo.recordLogin("ivan@trakia-uni.bg", {}, nullptr));
    QVERIFY(repo.saveProfile("ivan@trakia-uni.bg", validValues(), nullptr));
    const int id = idOf("Специалност");
    QCOMPARE(repo.valueCount(id), 1);
    QVERIFY(repo.removeField(id, nullptr));
    QVERIFY(!repo.student("ivan@trakia-uni.bg")->values.contains(id)); // ON DELETE CASCADE
}

void TestStudentRepository::removeStudent()
{
    StudentRepository repo;
    QVERIFY(repo.recordLogin("ivan@trakia-uni.bg", {}, nullptr));
    QVERIFY(repo.saveProfile("ivan@trakia-uni.bg", validValues(), nullptr));
    QVERIFY(repo.removeStudent("ivan@trakia-uni.bg", nullptr));
    QVERIFY(repo.students().isEmpty());
    QSqlQuery q(QStringLiteral("SELECT COUNT(*) FROM student_values"));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toInt(), 0); // стойностите изчезват със студента
    QVERIFY(!repo.removeStudent("ivan@trakia-uni.bg", nullptr));
}

QTEST_GUILESS_MAIN(TestStudentRepository)
#include "tst_studentrepository.moc"
