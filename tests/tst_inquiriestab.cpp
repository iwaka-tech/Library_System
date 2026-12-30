// Тестове за таба „Запитвания“: списъкът с въпроси, разговорът и отговорът.
// Таблиците и правилата под него се проверяват в tst_inquiries.

#include "database.h"
#include "inquiriestab.h"
#include "studentrepository.h"

#include <QComboBox>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalSpy>
#include <QSqlQuery>
#include <QTableWidget>
#include <QTextBlock>
#include <QTextBrowser>
#include <QtTest>

namespace {

const QString kIvan = QStringLiteral("ivan@trakia-uni.bg");
const QString kMaria = QStringLiteral("maria@trakia-uni.bg");

// Табът и частите му, които библиотекарят вижда и натиска.
struct Screen
{
    InquiriesTab tab;
    QSignalSpy waiting{&tab, &InquiriesTab::waitingChanged};
    QComboBox *filter = tab.findChild<QComboBox *>();
    QTableWidget *table = tab.findChild<QTableWidget *>();
    QTextBrowser *conversation = tab.findChild<QTextBrowser *>();
    QPlainTextEdit *text = tab.findChild<QPlainTextEdit *>();

    Screen() { tab.refresh(); }

    QPushButton *button(const QString &caption) const
    {
        for (QPushButton *b : tab.findChildren<QPushButton *>()) {
            if (b->text() == caption)
                return b;
        }
        return nullptr;
    }
    void showAll() { filter->setCurrentIndex(1); }
    QStringList column(int c) const
    {
        QStringList cells;
        for (int row = 0; row < table->rowCount(); ++row)
            cells << table->item(row, c)->text();
        return cells;
    }
    bool says(const QString &message) const // надписът до бутоните
    {
        for (const QLabel *label : tab.findChildren<QLabel *>()) {
            if (label->text() == message)
                return true;
        }
        return false;
    }
    // Адресите в разговора, които могат да се натиснат.
    QStringList links() const
    {
        QStringList list;
        for (QTextBlock b = conversation->document()->begin(); b.isValid(); b = b.next()) {
            for (auto it = b.begin(); !it.atEnd(); ++it) {
                const QString href = it.fragment().charFormat().anchorHref();
                if (!href.isEmpty())
                    list << href;
            }
        }
        return list;
    }
};

// Прозорецът с въпрос или грешка спира програмата, докато някой не отговори -
// затова отговорът се насрочва предварително. *shown получава текста му.
void answerNextBox(QMessageBox::StandardButton answer, QString *shown = nullptr)
{
    QTimer::singleShot(0, [answer, shown] {
        auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        QVERIFY(box);
        if (shown)
            *shown = box->text();
        box->button(answer)->click();
    });
}

} // namespace

class TestInquiriesTab : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void listsQuestionsInOrder();
    void showsWhoAsks();
    void studentTextIsNeverHtml();
    void onlyArticleAddressCanBeClicked_data();
    void onlyArticleAddressCanBeClicked();
    void replyReachesTheStudent();
    void newerMessageStaysWaiting();
    void draftStaysWithItsQuestion();
    void nothingMovesWhileTyping();
    void refreshKeepsSelectedText();
    void buttonsFollowTheText();
    void closesWithoutReply();
    void deletesOnlyAfterConfirmation();
    void replyToDeletedQuestionIsRefused();
    void databaseErrorIsShownInTheTab();

private:
    int ask(const QString &email, const QString &text, const QString &about = {});
    Inquiry questionOf(const QString &email) const; // последният му въпрос

    InquiryRepository m_repository;
};

void TestInquiriesTab::init()
{
    QString error;
    QVERIFY2(Database::open(QStringLiteral(":memory:"), &error), qPrintable(error));
    QVERIFY(StudentRepository().recordLogin(kIvan, QStringLiteral("Иван Петров"), nullptr));
    QVERIFY(StudentRepository().recordLogin(kMaria, QStringLiteral("Мария Иванова"), nullptr));
    QVERIFY(QSqlQuery().exec(QStringLiteral("INSERT INTO student_values SELECT '%1', id, 'Аграрен факултет'"
                                            " FROM student_fields WHERE label = 'Факултет'").arg(kIvan)));
}

void TestInquiriesTab::cleanup()
{
    Database::close();
}

int TestInquiriesTab::ask(const QString &email, const QString &text, const QString &about)
{
    return m_repository.ask(email, about, text, nullptr);
}

Inquiry TestInquiriesTab::questionOf(const QString &email) const
{
    const auto list = m_repository.own({email, {}}, nullptr);
    return list && !list->isEmpty() ? list->last() : Inquiry{};
}

void TestInquiriesTab::listsQuestionsInOrder()
{
    const int first = ask(kIvan, QStringLiteral("Първи"));
    ask(kMaria, QStringLiteral("Втори"));
    const int answered = ask(kMaria, QStringLiteral("Трети"));
    QVERIFY(m_repository.reply(answered, QStringLiteral("Да"), 100, nullptr));
    // Иван получава отговор и пита пак: вече чака по-отскоро от Мария.
    QVERIFY(m_repository.reply(first, QStringLiteral("Да"), 1, nullptr));
    QVERIFY(m_repository.write({kIvan, {}}, first, QStringLiteral("А кога?"), nullptr));

    Screen screen;
    QCOMPARE(screen.column(2), QStringList({QStringLiteral("Втори"), QStringLiteral("Първи")}));
    QCOMPARE(screen.waiting.last().first().toInt(), 2);
    QCOMPARE(screen.table->currentRow(), 0); // първият е отворен направо

    screen.showAll();
    QCOMPARE(screen.column(2), QStringList({QStringLiteral("Първи"), QStringLiteral("Трети"), QStringLiteral("Втори")}));
    QVERIFY(screen.table->item(0, 2)->font().bold());
    QVERIFY(!screen.table->item(1, 2)->font().bold()); // отговореният
    QVERIFY(screen.table->item(2, 2)->font().bold());
    QCOMPARE(screen.table->currentRow(), 2); // още е избран същият въпрос
}

void TestInquiriesTab::showsWhoAsks()
{
    QString key;
    ask(kIvan, QStringLiteral("С име"));
    ask(kMaria, QStringLiteral("Без факултет"));
    QVERIFY(m_repository.askAnonymously({}, QStringLiteral("Анонимен въпрос"), &key, nullptr));
    Screen screen;
    QCOMPARE(screen.column(1), QStringList({QStringLiteral("Иван Петров, Аграрен факултет"),
                                            QStringLiteral("Мария Иванова"), QStringLiteral("Анонимен")}));
    QVERIFY(screen.conversation->toPlainText().contains(QStringLiteral("Иван Петров, Аграрен факултет")));
    screen.table->selectRow(2);
    QVERIFY(screen.conversation->toPlainText().startsWith(QStringLiteral("Анонимен")));
}

void TestInquiriesTab::studentTextIsNeverHtml()
{
    const QString text = QStringLiteral("<img src=\"file:///C:/x.png\"> <a href=\"https://evil.example\">тук</a> %1 %5\n& край");
    StudentRepository().recordLogin(kMaria, QStringLiteral("<b>Мария</b>"), nullptr);
    ask(kMaria, text, QStringLiteral("<i>Химия</i>"));
    Screen screen;
    const QString shown = screen.conversation->toPlainText();
    QVERIFY2(shown.contains(text), qPrintable(shown));
    QVERIFY(shown.contains(QStringLiteral("<b>Мария</b>")));
    QVERIFY(shown.contains(QStringLiteral("<i>Химия</i>")));
    QVERIFY(screen.links().isEmpty());
}

void TestInquiriesTab::onlyArticleAddressCanBeClicked_data()
{
    QTest::addColumn<QString>("about");
    QTest::addColumn<QStringList>("links");
    QTest::newRow("статия") << "„Почви“ – Х. Иванов, 2024, https://doi.org/10.1000/a(b)&c"
                            << QStringList{"https://doi.org/10.1000/a(b)&c"};
    QTest::newRow("книга") << "„Почви“ – Х. Иванов, 2024" << QStringList();
    QTest::newRow("друг адрес") << "https://evil.example/10.1000/a" << QStringList();
    QTest::newRow("прилича на DOI") << "https://doi.org.evil.example/10.1000/a" << QStringList();
}

void TestInquiriesTab::onlyArticleAddressCanBeClicked()
{
    QFETCH(QString, about);
    QFETCH(QStringList, links);
    // Адрес в самия въпрос не става връзка, дори да е на статия.
    ask(kIvan, QStringLiteral("Имате ли я? https://doi.org/10.1000/a"), about);
    Screen screen;
    QCOMPARE(screen.links(), links);
    QVERIFY(screen.conversation->toPlainText().contains(about));
}

void TestInquiriesTab::replyReachesTheStudent()
{
    ask(kIvan, QStringLiteral("Имате ли учебник?"));
    ask(kMaria, QStringLiteral("До колко часа работите?"));
    Screen screen;
    screen.text->setPlainText(QStringLiteral("Да, в читалнята."));
    screen.button(QStringLiteral("Отговори"))->click();

    const Inquiry q = questionOf(kIvan);
    QCOMPARE(q.messages.size(), 2);
    QCOMPARE(q.messages.last().text, QStringLiteral("Да, в читалнята."));
    QVERIFY(q.messages.last().fromLibrary);
    QVERIFY(q.unread);
    QVERIFY(!q.waiting);

    // Отговореният излиза от списъка и се отваря следващият, с празно поле.
    QCOMPARE(screen.column(2), QStringList{QStringLiteral("До колко часа работите?")});
    QVERIFY(screen.conversation->toPlainText().contains(QStringLiteral("До колко часа работите?")));
    QVERIFY(screen.text->toPlainText().isEmpty());
    QVERIFY(screen.says(QStringLiteral("Отговорът е изпратен.")));
    QCOMPARE(screen.waiting.last().first().toInt(), 1);
}

// Студентът праща още нещо, докато библиотекарят пише: то не се губи.
void TestInquiriesTab::newerMessageStaysWaiting()
{
    const int id = ask(kIvan, QStringLiteral("Имате ли учебник?"));
    Screen screen;
    screen.text->setPlainText(QStringLiteral("Да."));
    QVERIFY(m_repository.write({kIvan, {}}, id, QStringLiteral("Трябва ми за утре!"), nullptr));
    screen.button(QStringLiteral("Отговори"))->click();
    QCOMPARE(screen.table->rowCount(), 1);
    QVERIFY(screen.conversation->toPlainText().contains(QStringLiteral("Трябва ми за утре!")));
    QVERIFY(screen.says(QStringLiteral("Отговорът е изпратен, но студентът междувременно е писал още нещо.")));
    QVERIFY(questionOf(kIvan).waiting);
}

void TestInquiriesTab::draftStaysWithItsQuestion()
{
    ask(kIvan, QStringLiteral("Първи"));
    ask(kMaria, QStringLiteral("Втори"));
    Screen screen;
    screen.text->setPlainText(QStringLiteral("Започнат отговор"));
    screen.table->selectRow(1);
    QVERIFY(screen.text->toPlainText().isEmpty());
    screen.showAll(); // редът се обръща, изборът остава
    QCOMPARE(screen.table->currentRow(), 0);
    screen.table->selectRow(1);
    QCOMPARE(screen.text->toPlainText(), QStringLiteral("Започнат отговор"));
    screen.tab.refresh();
    QCOMPARE(screen.text->toPlainText(), QStringLiteral("Започнат отговор"));
}

void TestInquiriesTab::nothingMovesWhileTyping()
{
    const int id = ask(kIvan, QStringLiteral("Първи"));
    Screen screen;
    screen.text->setPlainText(QStringLiteral("Здрав"));
    ask(kMaria, QStringLiteral("Втори"));
    QVERIFY(m_repository.write({kIvan, {}}, id, QStringLiteral("И още нещо"), nullptr));
    screen.tab.checkForNew(); // това прави таймерът
    QCOMPARE(screen.table->rowCount(), 1);
    QVERIFY(!screen.conversation->toPlainText().contains(QStringLiteral("И още нещо")));
    QCOMPARE(screen.waiting.last().first().toInt(), 2); // но броят в името на таба е верен

    screen.text->clear();
    screen.tab.checkForNew();
    QCOMPARE(screen.table->rowCount(), 2);
    QVERIFY(screen.conversation->toPlainText().contains(QStringLiteral("И още нещо")));
}

// Библиотекарят копира от въпроса, а в това време минава проверката за нови.
void TestInquiriesTab::refreshKeepsSelectedText()
{
    ask(kIvan, QStringLiteral("Въпрос"));
    Screen screen;
    screen.conversation->selectAll();
    ask(kMaria, QStringLiteral("Друг въпрос"));
    screen.tab.checkForNew();
    QCOMPARE(screen.table->rowCount(), 2);
    QVERIFY(screen.conversation->textCursor().hasSelection());
}

void TestInquiriesTab::buttonsFollowTheText()
{
    Screen screen;
    QPushButton *reply = screen.button(QStringLiteral("Отговори"));
    QPushButton *noReply = screen.button(QStringLiteral("Не е нужен отговор"));
    QPushButton *remove = screen.button(QStringLiteral("Изтрий…"));
    // Няма въпроси: няма и какво да се натисне.
    QCOMPARE(screen.conversation->toPlainText(), QStringLiteral("Няма въпроси, които чакат отговор."));
    QVERIFY(!reply->isEnabled() && !noReply->isEnabled() && !remove->isEnabled() && !screen.text->isEnabled());

    ask(kIvan, QStringLiteral("Въпрос"));
    screen.tab.refresh();
    QVERIFY(!reply->isEnabled() && noReply->isEnabled() && remove->isEnabled() && screen.text->isEnabled());
    screen.text->setPlainText(QStringLiteral(" \n "));
    QVERIFY(!reply->isEnabled());
    screen.text->setPlainText(QStringLiteral("Да"));
    QVERIFY(reply->isEnabled() && !noReply->isEnabled());

    // Твърде дълъг отговор: казва се защо, а написаното остава.
    const QString tooLong(InquiryRepository::MaxTextLength + 1, QChar(u'я'));
    screen.text->setPlainText(tooLong);
    QString shown;
    answerNextBox(QMessageBox::Ok, &shown);
    reply->click();
    QCOMPARE(shown, QStringLiteral("Текстът е до 4000 знака."));
    QCOMPARE(screen.text->toPlainText(), tooLong);
}

void TestInquiriesTab::closesWithoutReply()
{
    ask(kIvan, QStringLiteral("Благодаря!"));
    Screen screen;
    screen.button(QStringLiteral("Не е нужен отговор"))->click();
    QCOMPARE(screen.table->rowCount(), 0);
    QCOMPARE(screen.waiting.last().first().toInt(), 0);
    QCOMPARE(questionOf(kIvan).messages.size(), 1); // студентът не получава нищо

    // Още може да му се отговори, но вече няма какво да се затваря.
    screen.showAll();
    QCOMPARE(screen.table->rowCount(), 1);
    QVERIFY(!screen.button(QStringLiteral("Не е нужен отговор"))->isEnabled());
}

void TestInquiriesTab::deletesOnlyAfterConfirmation()
{
    ask(kIvan, QStringLiteral("Реклама"));
    Screen screen;
    QPushButton *remove = screen.button(QStringLiteral("Изтрий…"));
    answerNextBox(QMessageBox::No);
    remove->click();
    QCOMPARE(screen.table->rowCount(), 1);

    answerNextBox(QMessageBox::Yes);
    remove->click();
    QCOMPARE(screen.table->rowCount(), 0);
    QCOMPARE(questionOf(kIvan).id, 0); // няма го и при студента
}

// Студентът изтрива въпроса си, докато библиотекарят пише, а друг студент
// пита: отговорът не бива да отиде при втория.
void TestInquiriesTab::replyToDeletedQuestionIsRefused()
{
    const int id = ask(kIvan, QStringLiteral("Личен въпрос"));
    Screen screen;
    screen.text->setPlainText(QStringLiteral("Здравейте, Иване…"));
    QVERIFY(m_repository.removeOwn({kIvan, {}}, id, nullptr));
    ask(kMaria, QStringLiteral("Друг въпрос"));

    QString shown;
    answerNextBox(QMessageBox::Ok, &shown);
    screen.button(QStringLiteral("Отговори"))->click();
    QCOMPARE(shown, QStringLiteral("Въпросът вече е изтрит."));
    QCOMPARE(questionOf(kMaria).messages.size(), 1);
    QCOMPARE(screen.column(2), QStringList{QStringLiteral("Друг въпрос")});
    QVERIFY(screen.text->toPlainText().isEmpty());
}

// Проверката е всяка минута: грешката не бива да отваря прозорец след прозорец.
void TestInquiriesTab::databaseErrorIsShownInTheTab()
{
    ask(kIvan, QStringLiteral("Въпрос"));
    Screen screen;
    QVERIFY(QSqlQuery().exec(QStringLiteral("ALTER TABLE inquiry_messages RENAME TO hidden")));
    screen.tab.checkForNew();
    bool shown = false;
    for (const QLabel *label : screen.tab.findChildren<QLabel *>())
        shown |= label->text().startsWith(QStringLiteral("Въпросите не могат да бъдат прочетени:"));
    QVERIFY(shown);
    QCOMPARE(screen.table->rowCount(), 1); // показаното остава

    QVERIFY(QSqlQuery().exec(QStringLiteral("ALTER TABLE hidden RENAME TO inquiry_messages")));
    screen.tab.checkForNew();
    for (const QLabel *label : screen.tab.findChildren<QLabel *>())
        QVERIFY(label->text().isEmpty());
}

QTEST_MAIN(TestInquiriesTab)
#include "tst_inquiriestab.moc"
