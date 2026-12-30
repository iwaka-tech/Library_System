// Тестове за папката с данните, за единственото копие на програмата и за
// българските бутони - трите неща, от които зависи готовата папка.

#include "bulgarian.h"
#include "datafolder.h"
#include "singlerun.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

class TestDataFolder : public QObject
{
    Q_OBJECT

private slots:
    void withoutFileUsesUserFolder();
    void fileChoosesFolder_data();
    void fileChoosesFolder();
    void onlyOneCopyRuns();
    void copiesOnDifferentDataAreIndependent();
    void lockFromAnotherComputerIsIgnored();
    void readOnlyPlaceIsNotAnotherCopy();
    void qtSpeaksBulgarian();

private:
    static void write(const QString &path, const QByteArray &data)
    {
        QFile f(path);
        QVERIFY2(f.open(QIODevice::WriteOnly), qPrintable(path));
        f.write(data);
    }
};

// Както при пускане от Qt Creator: до програмата няма data-folder.txt.
void TestDataFolder::withoutFileUsesUserFolder()
{
    QTemporaryDir program;
    QVERIFY(DataFolder::chosenIn(program.path()).isEmpty());
    QVERIFY(DataFolder::path().contains(QCoreApplication::applicationName()));
    QCOMPARE(DataFolder::settingsFile(), DataFolder::path() + QStringLiteral("/settings.ini"));
}

void TestDataFolder::fileChoosesFolder_data()
{
    QTest::addColumn<QByteArray>("text");
    QTest::addColumn<QString>("folder"); // спрямо временната папка; празно = не е избрана
    QTest::newRow("до папката на програмата") << QByteArray("..\\данни\r\n") << QStringLiteral("данни");
    QTest::newRow("с наклонена черта") << QByteArray("../данни") << QStringLiteral("данни");
    QTest::newRow("записан от Notepad с BOM") << QByteArray("\xEF\xBB\xBF..\\данни") << QStringLiteral("данни");
    QTest::newRow("вътре в програмата") << QByteArray(" data \n# бележка") << QStringLiteral("моята програма/data");
    QTest::newRow("празен файл") << QByteArray(" \r\n") << QString();
}

void TestDataFolder::fileChoosesFolder()
{
    QFETCH(QByteArray, text);
    QFETCH(QString, folder);
    QTemporaryDir dir;
    const QString program = dir.filePath(QStringLiteral("моята програма")); // кирилица и интервал
    QVERIFY(QDir().mkpath(program));
    write(program + QStringLiteral("/data-folder.txt"), text);
    const QString expected = folder.isEmpty() ? QString() : QDir::cleanPath(dir.filePath(folder));
    QCOMPARE(DataFolder::chosenIn(program), expected);

    // Пълен път: данните може да са и на друг диск.
    const QString full = QDir::cleanPath(dir.filePath(QStringLiteral("другаде/библиотека")));
    write(program + QStringLiteral("/data-folder.txt"), QDir::toNativeSeparators(full).toUtf8());
    QCOMPARE(DataFolder::chosenIn(program), full);
}

void TestDataFolder::onlyOneCopyRuns()
{
    QTemporaryDir dir;
    const QString lock = dir.filePath(QStringLiteral("данни/librarians.lock")); // папката още я няма
    auto first = std::make_unique<SingleRun>(lock);
    QVERIFY(first->isFirst());
    const SingleRun second(lock);
    QVERIFY(!second.isFirst());
    first.reset(); // програмата е затворена
    QVERIFY(SingleRun(lock).isFirst());
}

// Програмата на библиотекаря и студентската страна работят заедно.
void TestDataFolder::copiesOnDifferentDataAreIndependent()
{
    QTemporaryDir dir;
    const SingleRun librarians(dir.filePath(QStringLiteral("librarians.lock")));
    const SingleRun students(dir.filePath(QStringLiteral("students.lock")));
    QVERIFY(librarians.isFirst());
    QVERIFY(students.isFirst());
}

// Флашката е извадена, докато програмата работи, и папката се отваря на друг
// компютър: останалият файл не бива да я заключи завинаги.
void TestDataFolder::lockFromAnotherComputerIsIgnored()
{
    QTemporaryDir dir;
    const QString lock = dir.filePath(QStringLiteral("librarians.lock"));
    write(lock, "4\nLibrarySystem\nDRUG-KOMPYUTAR\n\n\n");
    {
        QFile file(lock);
        QVERIFY(file.open(QIODevice::ReadWrite));
        QVERIFY(file.setFileTime(QDateTime::currentDateTime().addSecs(-3600), QFileDevice::FileModificationTime));
    }
    QVERIFY(SingleRun(lock).isFirst());
}

// Файлът не може да бъде създаден: това не значи, че програмата вече работи.
void TestDataFolder::readOnlyPlaceIsNotAnotherCopy()
{
    QTemporaryDir dir;
    write(dir.filePath(QStringLiteral("файл")), "x");
    QVERIFY(SingleRun(dir.filePath(QStringLiteral("файл/librarians.lock"))).isFirst()); // „папката“ е файл
}

void TestDataFolder::qtSpeaksBulgarian()
{
    useBulgarianQt();
    QCOMPARE(QCoreApplication::translate("QPlatformTheme", "&Yes"), QStringLiteral("&Да"));
    QCOMPARE(QCoreApplication::translate("QPlatformTheme", "Cancel"), QStringLiteral("Отказ"));
}

QTEST_GUILESS_MAIN(TestDataFolder)
#include "tst_datafolder.moc"
