// Тестове за частите на прозореца за сканиране: списъкът със страниците,
// панелът, който пита за спорните места, и прозорецът за ключа на Google.

#include "fakegoogle.h"
#include "pagelist.h"
#include "reviewpanel.h"
#include "visionsettingsdialog.h"

#include <QCheckBox>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QtTest>

using Answer = Dispute::Answer;

class TestScanWidgets : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();
    void movesPagesWithinTheList_data();
    void movesPagesWithinTheList();
    void findsWhereThePageWillLand();
    void answersWithKeysAndText();
    void unreadPlaceIsTypedOrDropped();
    void coveredWordHasOneReading();
    void tellsDigitFromLetter();
    void acceptAllIsOnlyForGoogle();
    void messageHidesTheQuestion();
    void keyIsTriedBeforeSaving();
    void savedKeyIsHiddenAndCanBeForgotten();

private:
    static ScannedPage pageWith(const QString &ours, const QString &other);
    static QStringList texts(const QWidget &panel);
    static QPushButton *button(const QWidget &window, const QString &text);
    static QLineEdit *keyField(const QWidget &window);
};

namespace {

QString orderOf(const PageList &list)
{
    QString order;
    for (int i = 0; i < list.count(); ++i)
        order += list.item(i)->text();
    return order;
}

void fill(PageList &list)
{
    for (QChar c : QStringLiteral("123456"))
        list.addItem(QString(c));
}

} // namespace

void TestScanWidgets::initTestCase()
{
    qRegisterMetaType<Answer>();
    // Настройките на теста са отделно от тези на истинската програма.
    QStandardPaths::setTestModeEnabled(true);
    QFile::remove(VisionSettings::defaultFilePath());
}

void TestScanWidgets::cleanupTestCase()
{
    QFile::remove(VisionSettings::defaultFilePath());
}

ScannedPage TestScanWidgets::pageWith(const QString &ours, const QString &other)
{
    ScannedPage page;
    page.state = ScannedPage::State::Ready;
    page.checkedBy = SecondReader::Network;
    Dispute d;
    d.ours = ours;
    d.other = other;
    d.box = QRect(10, 10, 50, 20);
    page.text.disputes = {d};
    return page;
}

QStringList TestScanWidgets::texts(const QWidget &panel)
{
    QStringList result;
    for (const QLabel *label : panel.findChildren<QLabel *>())
        result << label->text();
    return result;
}

void TestScanWidgets::movesPagesWithinTheList_data()
{
    QTest::addColumn<QList<int>>("selected");
    QTest::addColumn<int>("target");
    QTest::addColumn<QString>("order");
    QTest::newRow("назад") << QList<int>{4} << 1 << "152346";
    QTest::newRow("напред") << QList<int>{0} << 3 << "231456";
    QTest::newRow("най-накрая") << QList<int>{0, 1} << 6 << "345612";
    QTest::newRow("най-отпред") << QList<int>{3, 5} << 0 << "461235";
    QTest::newRow("на същото място") << QList<int>{2} << 2 << "123456";
    QTest::newRow("събира избраните") << QList<int>{0, 5} << 3 << "231645";
}

void TestScanWidgets::movesPagesWithinTheList()
{
    QFETCH(QList<int>, selected);
    QFETCH(int, target);
    QFETCH(QString, order);
    PageList list;
    fill(list);
    QStringList moved;
    for (int row : selected) {
        list.item(row)->setSelected(true);
        moved << list.item(row)->text();
    }
    QSignalSpy reordered(&list, &PageList::reordered);
    list.moveSelected(target);
    QCOMPARE(orderOf(list), order);
    QCOMPARE(reordered.size(), 1);
    QStringList stillSelected; // избрани остават точно преместените
    for (int i = 0; i < list.count(); ++i) {
        if (list.item(i)->isSelected())
            stillSelected << list.item(i)->text();
    }
    QCOMPARE(stillSelected, moved);
}

void TestScanWidgets::findsWhereThePageWillLand()
{
    PageList list;
    fill(list);
    list.resize(4 * list.gridSize().width() + 40, 2 * list.gridSize().height() + 20); // 4 на ред
    list.show();
    QCoreApplication::processEvents();
    const auto cell = [&](int row) { return QRect(list.visualItemRect(list.item(row)).topLeft(), list.gridSize()); };
    QCOMPARE(list.targetAt(cell(2).center() - QPoint(20, 0)), 2); // лявата половина: пред страницата
    QCOMPARE(list.targetAt(cell(2).center() + QPoint(20, 0)), 3); // дясната: след нея
    QCOMPARE(list.targetAt(QPoint(cell(3).right() + 5, cell(3).center().y())), 4); // краят на първия ред
    QCOMPARE(list.targetAt(cell(5).center() + QPoint(60, 0)), 6);  // след последната
}

void TestScanWidgets::answersWithKeysAndText()
{
    ReviewPanel panel;
    panel.showDispute(12, pageWith(QStringLiteral("сърце"), QStringLiteral("сърпе")), 0);
    panel.show();
    panel.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&panel));
    QSignalSpy answered(&panel, &ReviewPanel::answered);
    const auto last = [&answered] { return answered.last().at(0).value<Answer>(); };

    QTest::keyClick(&panel, Qt::Key_1);
    QCOMPARE(answered.size(), 1);
    QCOMPARE(last(), Answer::Ours);
    QTest::keyClick(&panel, Qt::Key_2);
    QCOMPARE(answered.size(), 2);
    QCOMPARE(last(), Answer::Other);

    // Докато се пише, 1 и 2 са обикновени цифри.
    auto *edit = panel.findChild<QLineEdit *>();
    QCOMPARE(edit->text(), QStringLiteral("сърце")); // готово за поправка
    edit->setFocus();
    edit->selectAll();
    QTest::keyClicks(edit, " 12 mg ");
    QCOMPARE(answered.size(), 2);
    QTest::keyClick(edit, Qt::Key_Return);
    QCOMPARE(answered.size(), 3);
    QCOMPARE(last(), Answer::Typed);
    QCOMPARE(answered.last().at(1).toString(), QStringLiteral("12 mg"));
    QVERIFY(!edit->hasFocus()); // клавишите пак са за отговори

    // Написаното съвпада с един от прочитите - все едно е избран той.
    edit->setText(QStringLiteral("сърпе"));
    QTest::keyClick(edit, Qt::Key_Return);
    QCOMPARE(last(), Answer::Other);
}

// Никой не е прочел мястото: или се пише на ръка, или е петно.
void TestScanWidgets::unreadPlaceIsTypedOrDropped()
{
    ReviewPanel panel;
    panel.showDispute(3, pageWith(QString(), QString()), 0);
    panel.show();
    panel.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&panel));
    QSignalSpy answered(&panel, &ReviewPanel::answered);
    QVERIFY(texts(panel).contains(QStringLiteral("само петно")));
    auto *edit = panel.findChild<QLineEdit *>();
    QCOMPARE(edit->placeholderText(), QStringLiteral("Какво пише тук?"));

    QTest::keyClick(&panel, Qt::Key_2); // вторият бутон е скрит: и там нямаше да пише нищо
    QCOMPARE(answered.size(), 0);
    QTest::keyClick(&panel, Qt::Key_1);
    QCOMPARE(answered.size(), 1);
    QCOMPARE(answered.last().at(0).value<Answer>(), Answer::Ours);
    edit->setFocus();
    QTest::keyClicks(edit, "15");
    QTest::keyClick(edit, Qt::Key_Return);
    QCOMPARE(answered.last().at(0).value<Answer>(), Answer::Typed);
    QCOMPARE(answered.last().at(1).toString(), QStringLiteral("15"));

    // Следващото място пак е с два прочита.
    panel.showDispute(4, pageWith(QStringLiteral("9"), QStringLiteral("5")), 0);
    QTest::keyClick(&panel, Qt::Key_2);
    QCOMPARE(answered.last().at(0).value<Answer>(), Answer::Other);
    QVERIFY(edit->placeholderText().isEmpty() && !texts(panel).contains(QStringLiteral("само петно")));
}

// Половината дума е под петно, а двата прочита са еднакви: пита се липсва ли нещо.
void TestScanWidgets::coveredWordHasOneReading()
{
    const auto covered = [](const QString &ours, const QString &other) {
        ScannedPage page = pageWith(ours, other);
        page.text.disputes[0].covered = true;
        return page;
    };
    ReviewPanel panel;
    panel.show();
    panel.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&panel));
    QSignalSpy answered(&panel, &ReviewPanel::answered);
    panel.showDispute(3, covered(QStringLiteral("нама"), QStringLiteral("нама")), 0);
    QVERIFY(texts(panel).contains(QStringLiteral("нищо не липсва")));
    QCOMPARE(panel.findChild<QLineEdit *>()->text(), QStringLiteral("нама")); // остава да се допише
    QTest::keyClick(&panel, Qt::Key_2);
    QCOMPARE(answered.size(), 0);
    QTest::keyClick(&panel, Qt::Key_1);
    QCOMPARE(answered.last().at(0).value<Answer>(), Answer::Ours);
    // Другият прочит е различен: вижда повече или не вижда текст (петното е прочетено
    // като буква). И двете са възможен отговор.
    for (const QString &other : {QStringLiteral("намалява"), QString()}) {
        panel.showDispute(3, covered(QStringLiteral("нама"), other), 0);
        QVERIFY(!texts(panel).contains(QStringLiteral("нищо не липсва")));
        answered.clear();
        QTest::keyClick(&panel, Qt::Key_2);
        QCOMPARE(answered.size(), 1);
        QCOMPARE(answered.last().at(0).value<Answer>(), Answer::Other);
    }
}

void TestScanWidgets::tellsDigitFromLetter()
{
    ReviewPanel panel;
    panel.showDispute(1, pageWith(QStringLiteral("3A"), QStringLiteral("ЗA")), 0); // цифрата три и буквата зе
    const QStringList labels = texts(panel);
    QVERIFY(labels.contains(QStringLiteral("програмата, цифра 3")));
    QVERIFY(labels.contains(QStringLiteral("ИИ, буква З")));
    panel.showDispute(1, pageWith(QStringLiteral("сърце"), QStringLiteral("сърпе")), 0);
    QVERIFY(texts(panel).contains(QStringLiteral("програмата"))); // тук разликата се вижда
}

void TestScanWidgets::acceptAllIsOnlyForGoogle()
{
    ReviewPanel panel;
    ScannedPage page = pageWith(QStringLiteral("сърце"), QStringLiteral("сърпе"));
    page.text.disputes << page.text.disputes.first();
    const QString accept = QStringLiteral("Приеми Google за всички 2 места на страницата");
    panel.showDispute(1, page, 0);
    QVERIFY(button(panel, accept)->isHidden());
    page.checkedBy = SecondReader::Google;
    panel.showDispute(1, page, 0);
    QVERIFY(!button(panel, accept)->isHidden());
}

void TestScanWidgets::messageHidesTheQuestion()
{
    ReviewPanel panel;
    panel.showDispute(1, pageWith(QStringLiteral("а"), QStringLiteral("б")), 0);
    panel.showMessage(QStringLiteral("Няма места за проверка."));
    panel.show();
    panel.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&panel));
    QSignalSpy answered(&panel, &ReviewPanel::answered);
    QTest::keyClick(&panel, Qt::Key_1);
    QCOMPARE(answered.size(), 0); // няма въпрос - няма и отговор
}

QPushButton *TestScanWidgets::button(const QWidget &window, const QString &text)
{
    for (QPushButton *b : window.findChildren<QPushButton *>()) {
        if (b->text() == text)
            return b;
    }
    return nullptr;
}

QLineEdit *TestScanWidgets::keyField(const QWidget &window)
{
    for (QLineEdit *edit : window.findChildren<QLineEdit *>()) {
        if (edit->echoMode() == QLineEdit::Password) // написаното не се вижда на екрана
            return edit;
    }
    return nullptr;
}

void TestScanWidgets::keyIsTriedBeforeSaving()
{
    FakeGoogle google;
    google.replies = {{400, R"({"error": {"code": 400, "message": "API key not valid.", "details": [{"reason": "API_KEY_INVALID"}]}})"},
                      {200, replyWith({word(QStringLiteral("книга"), 10, QStringLiteral("LINE_BREAK"))})}};
    VisionSettings settings;
    settings.endpoint = google.url();
    QVERIFY(settings.save(nullptr));

    VisionSettingsDialog dialog;
    QLineEdit *key = keyField(dialog);
    QPushButton *tryKey = button(dialog, QStringLiteral("Пробвай ключа"));
    QPushButton *save = button(dialog, QStringLiteral("Запиши"));
    QVERIFY(key && tryKey && save);
    QVERIFY(!tryKey->isEnabled()); // още няма какво да се пробва

    // Включена проверка без ключ не се записва.
    dialog.findChild<QCheckBox *>()->setChecked(true);
    save->click();
    QVERIFY(dialog.result() != QDialog::Accepted);
    QVERIFY(texts(dialog).contains(QStringLiteral("За проверката е нужен API ключ.")));

    key->setText(QStringLiteral("wrong-key"));
    tryKey->click();
    QVERIFY(!tryKey->isEnabled()); // докато чака отговора
    QTRY_VERIFY(texts(dialog).join(QLatin1Char(' ')).contains(QStringLiteral("Google не приема ключа")));
    QCOMPARE(VisionUsage().used(), 0); // отказаната страница не се брои

    key->setText(QStringLiteral(" good-key ")); // с интервали от копирането
    tryKey->click();
    QTRY_VERIFY(texts(dialog).contains(QStringLiteral("Ключът работи.")));
    QVERIFY(google.requests.last().contains("good-key\r\n"));
    QCOMPARE(VisionUsage().used(), 1);
    QVERIFY(VisionSettings::load().apiKey.isEmpty()); // пробването не записва

    save->click();
    QCOMPARE(dialog.result(), int(QDialog::Accepted));
    QCOMPARE(VisionSettings::load().apiKey, QStringLiteral("good-key"));
    QVERIFY(VisionSettings::load().isReady());
}

void TestScanWidgets::savedKeyIsHiddenAndCanBeForgotten()
{
    VisionSettings settings;
    settings.enabled = true;
    settings.apiKey = QStringLiteral("good-key");
    QVERIFY(settings.save(nullptr));

    VisionSettingsDialog dialog;
    QVERIFY(keyField(dialog)->text().isEmpty()); // записаният ключ не се показва пак
    QPushButton *forget = button(dialog, QStringLiteral("Изтрий ключа"));
    QVERIFY(!forget->isHidden());

    // Въпросът "Да изтрия ли…" спира програмата, докато някой не отговори.
    const auto answerWith = [](QMessageBox::StandardButton answer) {
        QTimer::singleShot(0, [answer] {
            auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            QVERIFY(box);
            box->button(answer)->click();
        });
    };
    answerWith(QMessageBox::No);
    forget->click();
    QCOMPARE(VisionSettings::load().apiKey, QStringLiteral("good-key"));

    answerWith(QMessageBox::Yes);
    forget->click();
    QVERIFY(VisionSettings::load().apiKey.isEmpty());
    QVERIFY(!VisionSettings::load().enabled);
    QVERIFY(forget->isHidden());
}

QTEST_MAIN(TestScanWidgets)
#include "tst_scanwidgets.moc"
