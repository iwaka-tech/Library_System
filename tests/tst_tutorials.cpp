// Тестове за видео уроците: списък и търсене на видеото в папките.

#include "tutorials.h"

#include <QRegularExpression>
#include <QSet>
#include <QTemporaryDir>
#include <QtTest>

class TestTutorials : public QObject
{
    Q_OBJECT

private slots:
    void listIsConsistent();
    void byId();
    void notFoundWhenFolderEmpty();
    void findsVideoByExtension();
    void firstFolderWins();
    void emptyFileIsIgnored();
    void unknownIdIsNotSearched();

private:
    static void touch(const QString &path, const QByteArray &data = "video")
    {
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(data);
    }
};

void TestTutorials::listIsConsistent()
{
    QSet<QString> ids;
    for (const Tutorial &t : Tutorials::all()) {
        QVERIFY(!t.title.isEmpty());
        QVERIFY(!t.description.isEmpty());
        // id става име на файл - само малки латински букви и тире
        QVERIFY2(QRegularExpression("^[a-z-]+$").match(t.id).hasMatch(), qPrintable(t.id));
        QVERIFY2(!ids.contains(t.id), qPrintable(t.id));
        ids.insert(t.id);
    }
    QVERIFY(ids.contains("upload"));
    QVERIFY(ids.contains("statistics"));
}

void TestTutorials::byId()
{
    QCOMPARE(Tutorials::byId("scan").title, QStringLiteral("Сканиране на хартиена книга"));
    QVERIFY(Tutorials::byId("nope").id.isEmpty());
}

void TestTutorials::notFoundWhenFolderEmpty()
{
    QTemporaryDir dir;
    QVERIFY(Tutorials::findVideo("upload", {dir.path()}).isEmpty());
    QVERIFY(Tutorials::findVideo("upload", {dir.filePath("missing")}).isEmpty());
}

void TestTutorials::findsVideoByExtension()
{
    QTemporaryDir dir;
    touch(dir.filePath("upload.webm"));
    QCOMPARE(QFileInfo(Tutorials::findVideo("upload", {dir.path()})).fileName(), QStringLiteral("upload.webm"));
    touch(dir.filePath("upload.mp4")); // mp4 е с предимство
    QCOMPARE(QFileInfo(Tutorials::findVideo("upload", {dir.path()})).fileName(), QStringLiteral("upload.mp4"));
    touch(dir.filePath("scan.txt"));   // не е видео формат
    QVERIFY(Tutorials::findVideo("scan", {dir.path()}).isEmpty());
}

void TestTutorials::firstFolderWins()
{
    QTemporaryDir user, install;
    touch(install.filePath("scan.mp4"));
    QCOMPARE(QFileInfo(Tutorials::findVideo("scan", {user.path(), install.path()})).dir().absolutePath(),
             QDir(install.path()).absolutePath());
    touch(user.filePath("scan.mp4")); // по-новото видео на библиотеката замества това от инсталацията
    QCOMPARE(QFileInfo(Tutorials::findVideo("scan", {user.path(), install.path()})).dir().absolutePath(),
             QDir(user.path()).absolutePath());
}

void TestTutorials::emptyFileIsIgnored()
{
    QTemporaryDir dir;
    touch(dir.filePath("import.mp4"), QByteArray());
    QVERIFY(Tutorials::findVideo("import", {dir.path()}).isEmpty());
}

void TestTutorials::unknownIdIsNotSearched()
{
    QTemporaryDir dir;
    touch(dir.filePath("other.mp4"));
    QVERIFY(Tutorials::findVideo("other", {dir.path()}).isEmpty());
    QVERIFY(Tutorials::findVideo("../other", {dir.path()}).isEmpty());
}

QTEST_GUILESS_MAIN(TestTutorials)
#include "tst_tutorials.moc"
