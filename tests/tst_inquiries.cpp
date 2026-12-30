// Тестове за „Питай библиотеката“ (InquiryRepository): въпроси с име и
// анонимни, разговорът с библиотеката и кой какво вижда.

#include "database.h"
#include "inquiries.h"
#include "studentrepository.h"

#include <QSqlQuery>
#include <QSqlRecord>
#include <QtTest>

class TestInquiries : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void namedQuestionShowsNameAndFaculty();
    void identityWithoutNameOrFaculty();
    void anonymousQuestionLeavesNoTrace();
    void onlyTheKeyOpensAnonymousQuestion();
    void otherStudentsCannotTouchQuestion();
    void conversation();
    void replyKeepsNewerMessageWaiting();
    void seenKeepsNewerReplyUnread();
    void lateRequestDoesNotGoBack();
    void closeWithoutReply();
    void deletedQuestionCannotBeAnswered();
    void replyToDeletedQuestionDoesNotReachTheNext();
    void deletingProfileRemovesOnlyNamed();
    void eachQuestionHasExactlyOneOwner();
    void validation_data();
    void validation();

private:
    static void addStudent(const QString &email, const QString &name);
    static Inquiry only(const InquiryOwner &owner); // единственият му въпрос
    static int facultyField();

    InquiryRepository m_repository;
    QString m_error;
};

namespace {
const QString kIvan = QStringLiteral("ivan@trakia-uni.bg");
const QString kMaria = QStringLiteral("maria@trakia-uni.bg");
const QString kFaculty = QStringLiteral("Аграрен факултет");
} // namespace

int TestInquiries::facultyField()
{
    for (const StudentField &f : StudentRepository().fields())
        if (f.label == QStringLiteral("Факултет"))
            return f.id;
    return 0;
}

void TestInquiries::addStudent(const QString &email, const QString &name)
{
    QString error;
    QVERIFY2(StudentRepository().recordLogin(email, name, &error), qPrintable(error));
    // Направо в таблицата: за тези тестове стига само факултетът.
    QSqlQuery q;
    q.prepare("INSERT INTO student_values (student_email, field_id, value) VALUES (?, ?, ?)");
    q.addBindValue(email);
    q.addBindValue(facultyField());
    q.addBindValue(kFaculty);
    QVERIFY(q.exec());
}

Inquiry TestInquiries::only(const InquiryOwner &owner)
{
    const auto list = InquiryRepository().own(owner, nullptr);
    return list && list->size() == 1 ? list->first() : Inquiry{};
}

void TestInquiries::init()
{
    m_error.clear();
    QVERIFY2(Database::open(QStringLiteral(":memory:"), &m_error), qPrintable(m_error));
    addStudent(kIvan, QStringLiteral("Иван Петров"));
    addStudent(kMaria, QStringLiteral("Мария Иванова"));
}

void TestInquiries::cleanup()
{
    Database::close();
}

void TestInquiries::namedQuestionShowsNameAndFaculty()
{
    const int id = m_repository.ask(QStringLiteral(" Ivan@Trakia-Uni.bg "), QStringLiteral("Лекции\nпо химия"),
                                    QStringLiteral("  Има ли по-ново издание?  "), &m_error);
    QVERIFY2(id > 0, qPrintable(m_error));

    const auto all = m_repository.all(&m_error);
    QVERIFY2(all, qPrintable(m_error));
    QCOMPARE(all->size(), 1);
    const Inquiry &q = all->first();
    QCOMPARE(q.id, id);
    QVERIFY(!q.anonymous);
    // Това, което студентът вижда преди изпращане, е и което вижда библиотекарят.
    QCOMPARE(q.student.name, QStringLiteral("Иван Петров"));
    QCOMPARE(q.student.faculty, kFaculty);
    const StudentIdentity shown = m_repository.identity(kIvan);
    QCOMPARE(shown.name, q.student.name);
    QCOMPARE(shown.faculty, q.student.faculty);

    QCOMPARE(q.about, QStringLiteral("Лекции по химия"));
    QCOMPARE(q.messages.size(), 1);
    QCOMPARE(q.messages[0].text, QStringLiteral("Има ли по-ново издание?"));
    QCOMPARE(q.messages[0].date, QDate::currentDate());
    QVERIFY(!q.messages[0].fromLibrary);
    QVERIFY(q.waiting);
    QVERIFY(!q.unread);
}

void TestInquiries::identityWithoutNameOrFaculty()
{
    const QString noName = QStringLiteral("no.name@trakia-uni.bg");
    addStudent(noName, QString());
    QCOMPARE(m_repository.identity(noName).name, noName);

    // Библиотеката преименува полето - пак се намира; махне ли го - остава
    // само името.
    QSqlQuery().exec("UPDATE student_fields SET label = 'Факултет или колеж' WHERE label = 'Факултет'");
    QCOMPARE(m_repository.identity(kIvan).faculty, kFaculty);
    QVERIFY(m_repository.ask(kIvan, {}, QStringLiteral("Въпрос"), &m_error));
    QSqlQuery().exec("DELETE FROM student_fields WHERE label = 'Факултет или колеж'");
    QCOMPARE(m_repository.identity(kIvan).faculty, QString());
    const Inquiry q = only({kIvan, {}});
    QCOMPARE(q.student.name, QStringLiteral("Иван Петров"));
    QCOMPARE(q.student.faculty, QString());
}

// Най-важното обещание: в базата няма по какво да се познае кой пита.
void TestInquiries::anonymousQuestionLeavesNoTrace()
{
    QString key;
    QVERIFY2(m_repository.askAnonymously(QStringLiteral("Лекции по химия"), QStringLiteral("Мога ли да върна книгата по-късно?"),
                                         &key, &m_error) > 0, qPrintable(m_error));
    QVERIFY(key.size() >= 40);

    // Всичко, което е записано за въпроса, дума по дума.
    QStringList stored;
    for (const char *table : {"inquiries", "inquiry_messages"}) {
        QSqlQuery q(QStringLiteral("SELECT * FROM %1").arg(QLatin1String(table)));
        while (q.next())
            for (int c = 0; c < q.record().count(); ++c)
                stored << q.record().fieldName(c) + QLatin1Char('=') + q.value(c).toString();
    }
    const QString everything = stored.join(QLatin1Char('\n'));
    for (const QString &secret : {kIvan, kMaria, QStringLiteral("Петров"), kFaculty, key})
        QVERIFY2(!everything.contains(secret, Qt::CaseInsensitive), qPrintable(everything));
    QVERIFY2(stored.contains(QStringLiteral("student_email=")), qPrintable(everything)); // празно
    // Само дата: часът би подсказал кой е бил влязъл тогава.
    QVERIFY2(stored.contains(QStringLiteral("sent_on=") + QDate::currentDate().toString(Qt::ISODate)), qPrintable(everything));

    const Inquiry q = m_repository.all(&m_error).value().first();
    QVERIFY(q.anonymous);
    QCOMPARE(q.student.name, QString());
    QCOMPARE(q.student.faculty, QString());
}

void TestInquiries::onlyTheKeyOpensAnonymousQuestion()
{
    QString key;
    const int id = m_repository.askAnonymously({}, QStringLiteral("Въпрос"), &key, &m_error);
    QVERIFY(id > 0);
    // И самият студент без ключа не може да го види - базата не знае, че е негов.
    QCOMPARE(m_repository.own({kIvan, {}}, &m_error)->size(), 0);
    QCOMPARE(m_repository.own({kIvan, {QStringLiteral("друг ключ")}}, &m_error)->size(), 0);
    QCOMPARE(only({kIvan, {QStringLiteral("друг ключ"), key}}).id, id);

    QCOMPARE(m_repository.liveKeys({QStringLiteral("друг ключ"), key}), QStringList{key});
    QVERIFY(m_repository.removeOwn({kIvan, {key}}, id, &m_error));
    QCOMPARE(m_repository.liveKeys({key}), QStringList());
}

void TestInquiries::otherStudentsCannotTouchQuestion()
{
    const int id = m_repository.ask(kIvan, {}, QStringLiteral("Въпрос"), &m_error);
    const InquiryOwner other{kMaria, {}};
    QCOMPARE(m_repository.own(other, &m_error)->size(), 0);
    m_error = QStringLiteral("старо");
    QVERIFY(!m_repository.write(other, id, QStringLiteral("чуждо"), &m_error));
    QCOMPARE(m_error, QString()); // все едно няма такъв
    QVERIFY(!m_repository.markSeen(other, id, 100, &m_error));
    QVERIFY(!m_repository.removeOwn(other, id, &m_error));
    QCOMPARE(only({kIvan, {}}).messages.size(), 1);
}

void TestInquiries::conversation()
{
    const InquiryOwner ivan{kIvan, {}};
    const int id = m_repository.ask(kIvan, {}, QStringLiteral("Имате ли книгата?"), &m_error);
    QCOMPARE(m_repository.waitingCount(), 1);

    QVERIFY2(m_repository.reply(id, QStringLiteral(" Коя книга? "), only(ivan).lastMessageId(), &m_error), qPrintable(m_error));
    Inquiry q = only(ivan);
    QVERIFY(!q.waiting);
    QVERIFY(q.unread);
    QCOMPARE(q.messages.size(), 2);
    QVERIFY(q.messages[1].fromLibrary);
    QCOMPARE(q.messages[1].text, QStringLiteral("Коя книга?"));
    QCOMPARE(m_repository.waitingCount(), 0);

    QVERIFY(m_repository.markSeen(ivan, id, q.lastMessageId(), &m_error));
    QVERIFY(!only(ivan).unread);

    QVERIFY(m_repository.write(ivan, id, QStringLiteral("„Обща химия“"), &m_error));
    q = only(ivan);
    QVERIFY(q.waiting);
    QVERIFY(!q.unread);
    QCOMPARE(q.messages.size(), 3);
    QCOMPARE(m_repository.waitingCount(), 1);
}

// Студентът допълва въпроса, докато библиотекарят вече пише отговора си.
void TestInquiries::replyKeepsNewerMessageWaiting()
{
    const InquiryOwner ivan{kIvan, {}};
    const int id = m_repository.ask(kIvan, {}, QStringLiteral("Първо"), &m_error);
    const int onScreen = only(ivan).lastMessageId();
    QVERIFY(m_repository.write(ivan, id, QStringLiteral("Второ"), &m_error));
    QVERIFY(m_repository.reply(id, QStringLiteral("Отговор на първото"), onScreen, &m_error));
    QVERIFY(only(ivan).waiting);
}

// Отговорът идва, след като студентът е заредил екрана: остава „нов“.
void TestInquiries::seenKeepsNewerReplyUnread()
{
    const InquiryOwner ivan{kIvan, {}};
    const int id = m_repository.ask(kIvan, {}, QStringLiteral("Въпрос"), &m_error);
    const int onScreen = only(ivan).lastMessageId();
    QVERIFY(m_repository.reply(id, QStringLiteral("Отговор"), onScreen, &m_error));
    QVERIFY(m_repository.markSeen(ivan, id, onScreen, &m_error));
    QVERIFY(only(ivan).unread);
}

void TestInquiries::lateRequestDoesNotGoBack()
{
    const InquiryOwner ivan{kIvan, {}};
    const int id = m_repository.ask(kIvan, {}, QStringLiteral("Въпрос"), &m_error);
    const int first = only(ivan).lastMessageId();
    QVERIFY(m_repository.reply(id, QStringLiteral("Отговор"), first, &m_error));
    QVERIFY(m_repository.markSeen(ivan, id, only(ivan).lastMessageId(), &m_error));
    QVERIFY(m_repository.markSeen(ivan, id, first, &m_error)); // закъсняла заявка
    QVERIFY(!only(ivan).unread);
}

void TestInquiries::closeWithoutReply()
{
    const InquiryOwner ivan{kIvan, {}};
    const int id = m_repository.ask(kIvan, {}, QStringLiteral("Благодаря!"), &m_error);
    QVERIFY(m_repository.closeWithoutReply(id, only(ivan).lastMessageId(), &m_error));
    const Inquiry q = only(ivan);
    QVERIFY(!q.waiting);
    QVERIFY(!q.unread); // студентът не получава празен „нов отговор“
    QCOMPARE(q.messages.size(), 1);
}

void TestInquiries::deletedQuestionCannotBeAnswered()
{
    const int id = m_repository.ask(kIvan, {}, QStringLiteral("Въпрос"), &m_error);
    QVERIFY(m_repository.removeOwn({kIvan, {}}, id, &m_error));
    QVERIFY(!m_repository.reply(id, QStringLiteral("Отговор"), 1, &m_error));
    QCOMPARE(m_error, QStringLiteral("Въпросът вече е изтрит."));
    m_error.clear();
    QVERIFY(!m_repository.closeWithoutReply(id, 1, &m_error));
    QCOMPARE(m_error, QStringLiteral("Въпросът вече е изтрит."));
    QVERIFY(m_repository.remove(id, &m_error)); // целта е постигната - няма го

    QSqlQuery left(QStringLiteral("SELECT COUNT(*) FROM inquiry_messages"));
    QVERIFY(left.next());
    QCOMPARE(left.value(0).toInt(), 0);
}

// Студентът изтрива въпроса си, докато библиотекарят му пише, и веднага след
// това пита друг студент. Отговорът не бива да отиде при него.
void TestInquiries::replyToDeletedQuestionDoesNotReachTheNext()
{
    const int first = m_repository.ask(kIvan, {}, QStringLiteral("Личен въпрос"), &m_error);
    const int shown = only({kIvan, {}}).lastMessageId();
    QVERIFY(m_repository.removeOwn({kIvan, {}}, first, &m_error));
    const int second = m_repository.ask(kMaria, {}, QStringLiteral("Друг въпрос"), &m_error);
    QVERIFY(second > first);

    QVERIFY(!m_repository.reply(first, QStringLiteral("Отговор за Иван"), shown, &m_error));
    QVERIFY(!m_repository.closeWithoutReply(first, shown, &m_error));
    QVERIFY(m_repository.remove(first, &m_error)); // вече го няма - няма и какво да се трие
    const Inquiry other = only({kMaria, {}});
    QCOMPARE(other.messages.size(), 1);
    QVERIFY(other.waiting);
}

void TestInquiries::deletingProfileRemovesOnlyNamed()
{
    QString key;
    QVERIFY(m_repository.ask(kIvan, {}, QStringLiteral("С име"), &m_error));
    QVERIFY(m_repository.askAnonymously({}, QStringLiteral("Анонимен"), &key, &m_error));
    QVERIFY(StudentRepository().removeStudent(kIvan, &m_error));
    const auto all = m_repository.all(&m_error);
    QCOMPARE(all->size(), 1);
    QVERIFY(all->first().anonymous);
}

// Последната преграда е в самата база: дори при грешка в кода не може да се
// запише въпрос, който е и анонимен, и с име.
void TestInquiries::eachQuestionHasExactlyOneOwner()
{
    const QString hash(64, QLatin1Char('a'));
    QSqlQuery q;
    QVERIFY(!q.exec(QStringLiteral("INSERT INTO inquiries (student_email, key_hash) VALUES ('%1', '%2')").arg(kIvan, hash)));
    QVERIFY(!q.exec(QStringLiteral("INSERT INTO inquiries (student_email, key_hash) VALUES (NULL, NULL)")));
    QVERIFY(q.exec(QStringLiteral("INSERT INTO inquiries (key_hash) VALUES ('%1')").arg(hash)));
}

void TestInquiries::validation_data()
{
    QTest::addColumn<QString>("about");
    QTest::addColumn<QString>("text");
    QTest::addColumn<bool>("valid");
    const auto of = [](int length) { return QString(length, QChar(u'я')); };
    QTest::newRow("празен") << "" << "" << false;
    QTest::newRow("само интервали") << "" << " \n\t " << false;
    QTest::newRow("най-дългият текст") << "" << of(InquiryRepository::MaxTextLength) << true;
    QTest::newRow("твърде дълъг текст") << "" << of(InquiryRepository::MaxTextLength + 1) << false;
    QTest::newRow("най-дългото „относно“") << of(InquiryRepository::MaxAboutLength) << "Въпрос" << true;
    QTest::newRow("твърде дълго „относно“") << of(InquiryRepository::MaxAboutLength + 1) << "Въпрос" << false;
    QTest::newRow("кавички и SQL") << "'; DROP TABLE inquiries; --" << "' OR 1=1" << true;
}

void TestInquiries::validation()
{
    QFETCH(QString, about);
    QFETCH(QString, text);
    QFETCH(bool, valid);
    QString key;
    QCOMPARE(m_repository.ask(kIvan, about, text, &m_error) > 0, valid);
    QCOMPARE(m_repository.askAnonymously(about, text, &key, &m_error) > 0, valid);
    QCOMPARE(!key.isEmpty(), valid); // без записан въпрос няма и ключ
    QCOMPARE(m_error.isEmpty(), valid);
    // Отказаният въпрос не оставя празен разговор в базата.
    QCOMPARE(m_repository.all(nullptr)->size(), valid ? 2 : 0);
    if (valid)
        QCOMPARE(m_repository.all(nullptr)->first().messages.first().text, text);

    // Същите правила важат и за следващите съобщения.
    if (about.isEmpty()) {
        const int id = m_repository.ask(kMaria, {}, QStringLiteral("Начало"), nullptr);
        QCOMPARE(m_repository.write({kMaria, {}}, id, text, &m_error), valid);
        QCOMPARE(m_repository.reply(id, text, 0, &m_error), valid);
    }
}

QTEST_GUILESS_MAIN(TestInquiries)
#include "tst_inquiries.moc"
