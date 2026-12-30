// Тестове за електронните издания: формати, четене на данните от файла,
// хранилището на файлове и EditionRepository.
//
// Тестовите файлове (EPUB, DOCX, PDF, FB2, MOBI…) се сглобяват тук, в кода -
// така тестът не зависи от чужди книги и се вижда точно какво има в тях.

#include "categoryrepository.h"
#include "database.h"
#include "ebookmetadata.h"
#include "editionrepository.h"
#include "editionsummary.h"

#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

#include <private/qzipwriter_p.h>

class TestEditions : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    // --- формати ---
    void formatFromFileName_data();
    void formatFromFileName();
    void contentMatches_data();
    void contentMatches();
    void emptyFileIsRejected();

    // --- данни от файла ---
    void epubMetadata();
    void docxMetadata();
    void odtMetadata();
    void fb2Metadata();
    void pdfInfoDictionary();
    void pdfUtf16Title();
    void pdfXmp();
    void mobiExth();
    void fileNameFallback_data();
    void fileNameFallback();

    // --- хранилище ---
    void storeUsesHashAsName();
    void pathForRejectsTraversal();

    // --- EditionRepository ---
    void prepareReadsMetadata();
    void insertCopiesFileAndSaves();
    void sameFileTwiceIsRejected();
    void renamedFileIsRejected();
    void validate_data();
    void validate();
    void searchByTextCategoryAndFormat();
    void updateChangesDataOnly();
    void removeDeletesFile();
    void verifyDetectsChangedFile();
    void categoryWithEditionCannotBeDeleted();
    void summaryIsSavedAndReplaced();
    void summaryBelongsToItsBook();

private:
    QString write(const QString &name, const QByteArray &data);
    QString makeZip(const QString &name, const QList<QPair<QString, QByteArray>> &files);
    QString makeEpub(const QString &name = QStringLiteral("book.epub"));
    QString makePdf(const QString &name, const QByteArray &info);

    QTemporaryDir m_dir;
    QString m_storeRoot;
};

// ---------------------------------------------------------------------

void TestEditions::init()
{
    QVERIFY(Database::open(QStringLiteral(":memory:"), nullptr));
    m_storeRoot = m_dir.filePath(QStringLiteral("store-%1").arg(QRandomGenerator::global()->generate()));
}

void TestEditions::cleanup()
{
    Database::close();
}

QString TestEditions::write(const QString &name, const QByteArray &data)
{
    const QString path = m_dir.filePath(name);
    QFile f(path);
    if (f.open(QIODevice::WriteOnly))
        f.write(data);
    return path;
}

QString TestEditions::makeZip(const QString &name, const QList<QPair<QString, QByteArray>> &files)
{
    const QString path = m_dir.filePath(name);
    QZipWriter zip(path);
    for (const auto &f : files)
        zip.addFile(f.first, f.second);
    zip.close();
    return path;
}

QString TestEditions::makeEpub(const QString &name)
{
    return makeZip(name, {
        {"mimetype", "application/epub+zip"},
        {"META-INF/container.xml",
         R"(<?xml version="1.0"?><container xmlns="urn:oasis:names:tc:opendocument:xmlns:container">)"
         R"(<rootfiles><rootfile full-path="OEBPS/content.opf" media-type="application/oebps-package+xml"/></rootfiles></container>)"},
        {"OEBPS/content.opf",
         QStringLiteral(R"(<?xml version="1.0" encoding="UTF-8"?><package xmlns="http://www.idpf.org/2007/opf" version="3.0">)"
                        R"(<metadata xmlns:dc="http://purl.org/dc/elements/1.1/">)"
                        R"(<dc:title>Под игото</dc:title><dc:creator>Иван Вазов</dc:creator>)"
                        R"(<dc:date>1894-01-01</dc:date><dc:identifier>urn:isbn:978-954-528-000-9</dc:identifier>)"
                        R"(<dc:identifier>id-123</dc:identifier><dc:language>bg</dc:language>)"
                        R"(<dc:publisher>Изток-Запад</dc:publisher><dc:description>&lt;p&gt;Роман за &lt;b&gt;Априлското&lt;/b&gt; въстание&lt;/p&gt;</dc:description>)"
                        R"(</metadata></package>)").toUtf8()},
    });
}

QString TestEditions::makePdf(const QString &name, const QByteArray &info)
{
    return write(name, "%PDF-1.4\n1 0 obj\n<< /Type /Catalog >>\nendobj\n2 0 obj\n" + info
                           + "\nendobj\ntrailer\n<< /Root 1 0 R /Info 2 0 R >>\n%%EOF\n");
}

// --- формати -----------------------------------------------------------

void TestEditions::formatFromFileName_data()
{
    QTest::addColumn<QString>("name");
    QTest::addColumn<QString>("format");
    QTest::newRow("epub") << "a.epub" << "epub";
    QTest::newRow("главни букви") << "Книга.PDF" << "pdf";
    QTest::newRow("две точки") << "том.1.fb2" << "fb2";
    QTest::newRow("azw3") << "x.azw3" << "azw3";
    QTest::newRow("exe") << "virus.exe" << "";
    QTest::newRow("скрито exe") << "book.pdf.exe" << "";
    QTest::newRow("без разширение") << "README" << "";
}

void TestEditions::formatFromFileName()
{
    QFETCH(QString, name);
    QFETCH(QString, format);
    QCOMPARE(EditionFormat::fromFileName(name), format);
}

void TestEditions::contentMatches_data()
{
    QTest::addColumn<QString>("format");
    QTest::addColumn<QByteArray>("content");
    QTest::addColumn<bool>("ok");
    QByteArray mobi(68, '\0');
    mobi.replace(60, 8, "BOOKMOBI");
    QTest::newRow("pdf") << "pdf" << QByteArray("%PDF-1.7\n...") << true;
    QTest::newRow("pdf с байтове отпред") << "pdf" << QByteArray("\r\n%PDF-1.7") << true;
    QTest::newRow("текст като pdf") << "pdf" << QByteArray("hello") << false;
    QTest::newRow("doc") << "doc" << QByteArray::fromHex("D0CF11E0A1B11AE10000") << true;
    QTest::newRow("exe като doc") << "doc" << QByteArray("MZ\x90\x00") << false;
    QTest::newRow("mobi") << "mobi" << mobi << true;
    QTest::newRow("azw3") << "azw3" << mobi << true;
    QTest::newRow("cbr") << "cbr" << QByteArray("Rar!\x1A\x07\x01\x00") << true;
    QTest::newRow("fb2") << "fb2" << QByteArray("<?xml version=\"1.0\"?><FictionBook>") << true;
    QTest::newRow("txt") << "txt" << QByteArray("Обикновен текст") << true;
    QTest::newRow("двоичен като txt") << "txt" << QByteArray("MZ\x00\x00", 4) << false;
    QTest::newRow("utf-16 txt") << "txt" << QByteArray("\xFF\xFEH\x00i\x00", 6) << true;
    QTest::newRow("не-zip като epub") << "epub" << QByteArray("hello") << false;
}

void TestEditions::contentMatches()
{
    QFETCH(QString, format);
    QFETCH(QByteArray, content);
    QFETCH(bool, ok);
    const QString path = write(QStringLiteral("f.") + format, content);
    QString error;
    QCOMPARE(EditionFormat::contentMatches(format, path, &error), ok);
    QCOMPARE(error.isEmpty(), ok);
}

void TestEditions::emptyFileIsRejected()
{
    QString error;
    QVERIFY(!EditionFormat::contentMatches("txt", write("empty.txt", {}), &error));
    QVERIFY(error.contains(QStringLiteral("празен")));
}

// --- данни от файла ----------------------------------------------------

void TestEditions::epubMetadata()
{
    const EBookMetadata m = EBookMetadataReader::read(makeEpub(), "epub");
    QCOMPARE(m.title, QStringLiteral("Под игото"));
    QCOMPARE(m.author, QStringLiteral("Иван Вазов"));
    QCOMPARE(m.year, 1894);
    QCOMPARE(m.isbn, QStringLiteral("9789545280009")); // "id-123" не е ISBN и се пренебрегва
    QCOMPARE(m.language, QStringLiteral("bg"));
    QCOMPARE(m.publisher, QStringLiteral("Изток-Запад"));
    QCOMPARE(m.description, QStringLiteral("Роман за Априлското въстание")); // без HTML
    QVERIFY(EditionFormat::contentMatches("epub", makeEpub("b2.epub"), nullptr));
}

void TestEditions::docxMetadata()
{
    const QString path = makeZip("doc.docx", {
        {"word/document.xml", "<w:document/>"},
        {"docProps/core.xml",
         QStringLiteral(R"(<cp:coreProperties xmlns:cp="x" xmlns:dc="http://purl.org/dc/elements/1.1/" xmlns:dcterms="y">)"
                        R"(<dc:title>Лекции по информатика</dc:title><dc:creator>Мария Петрова</dc:creator>)"
                        R"(<dcterms:created>2024-03-01</dcterms:created></cp:coreProperties>)").toUtf8()},
    });
    QVERIFY(EditionFormat::contentMatches("docx", path, nullptr));
    const EBookMetadata m = EBookMetadataReader::read(path, "docx");
    QCOMPARE(m.title, QStringLiteral("Лекции по информатика"));
    QCOMPARE(m.author, QStringLiteral("Мария Петрова"));
    QCOMPARE(m.year, 0); // датата на файла не е година на изданието
}

void TestEditions::odtMetadata()
{
    const QString path = makeZip("doc.odt", {
        {"mimetype", "application/vnd.oasis.opendocument.text"},
        {"content.xml", "<office:document-content/>"},
        {"meta.xml",
         QStringLiteral(R"(<office:document-meta xmlns:office="o" xmlns:meta="m" xmlns:dc="http://purl.org/dc/elements/1.1/">)"
                        R"(<office:meta><dc:title>Курсова работа</dc:title><meta:initial-creator>Иван</meta:initial-creator>)"
                        R"(</office:meta></office:document-meta>)").toUtf8()},
    });
    QVERIFY(EditionFormat::contentMatches("odt", path, nullptr));
    const EBookMetadata m = EBookMetadataReader::read(path, "odt");
    QCOMPARE(m.title, QStringLiteral("Курсова работа"));
    QCOMPARE(m.author, QStringLiteral("Иван"));
}

void TestEditions::fb2Metadata()
{
    const QString path = write("book.fb2", QStringLiteral(
        R"(<?xml version="1.0" encoding="utf-8"?><FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0">)"
        R"(<description><title-info><author><first-name>Алеко</first-name><last-name>Константинов</last-name></author>)"
        R"(<book-title>Бай Ганьо</book-title><annotation><p>Невероятни разкази</p></annotation><date>1895</date><lang>bg</lang></title-info>)"
        R"(<publish-info><publisher>Захарий Стоянов</publisher><year>2010</year><isbn>0-306-40615-2</isbn></publish-info>)"
        R"(</description><body><section><p>Текст</p></section></body></FictionBook>)").toUtf8());
    const EBookMetadata m = EBookMetadataReader::read(path, "fb2");
    QCOMPARE(m.title, QStringLiteral("Бай Ганьо"));
    QCOMPARE(m.author, QStringLiteral("Алеко Константинов"));
    QCOMPARE(m.year, 2010); // годината на изданието (publish-info), не на написване
    QCOMPARE(m.isbn, QStringLiteral("0306406152"));
    QCOMPARE(m.publisher, QStringLiteral("Захарий Стоянов"));
    QCOMPARE(m.description, QStringLiteral("Невероятни разкази"));
    QCOMPARE(m.language, QStringLiteral("bg"));
}

void TestEditions::pdfInfoDictionary()
{
    const QString path = makePdf("a.pdf", "<< /Title (Algorithms \\(3rd ed.\\)) /Author (T. Cormen) >>");
    const EBookMetadata m = EBookMetadataReader::read(path, "pdf");
    QCOMPARE(m.title, QStringLiteral("Algorithms (3rd ed.)"));
    QCOMPARE(m.author, QStringLiteral("T. Cormen"));
}

void TestEditions::pdfUtf16Title()
{
    // Кирилица в PDF: UTF-16BE с BOM, записан като шестнадесетичен низ.
    QByteArray hex = "FEFF";
    for (const QChar c : QStringLiteral("Тютюн"))
        hex += QByteArray::number(c.unicode(), 16).rightJustified(4, '0').toUpper();
    const QString path = makePdf("b.pdf", "<< /Title <" + hex + "> /Author (Microsoft Word - x.docx) >>");
    QCOMPARE(EBookMetadataReader::read(path, "pdf").title, QStringLiteral("Тютюн"));

    const QString word = makePdf("c.pdf", "<< /Title (Microsoft Word - Glava1.docx) >>");
    QCOMPARE(EBookMetadataReader::read(word, "pdf").title, QStringLiteral("c")); // от името на файла
}

void TestEditions::pdfXmp()
{
    const QString path = makePdf("d.pdf", QStringLiteral(
        "<< /Type /Metadata >>\nstream\n<x:xmpmeta><rdf:RDF><rdf:Description>"
        "<dc:title><rdf:Alt><rdf:li xml:lang=\"x-default\">Железният светилник</rdf:li></rdf:Alt></dc:title>"
        "<dc:creator><rdf:Seq><rdf:li>Димитър Талев</rdf:li></rdf:Seq></dc:creator>"
        "</rdf:Description></rdf:RDF></x:xmpmeta>\nendstream").toUtf8());
    const EBookMetadata m = EBookMetadataReader::read(path, "pdf");
    QCOMPARE(m.title, QStringLiteral("Железният светилник"));
    QCOMPARE(m.author, QStringLiteral("Димитър Талев"));
}

void TestEditions::mobiExth()
{
    // Минимален MOBI: PalmDB заглавие (78 байта) + списък със записи +
    // запис 0 с PalmDOC (16) и MOBI заглавие, след което EXTH.
    auto be32 = [](quint32 v) {
        QByteArray b(4, '\0');
        for (int i = 0; i < 4; ++i)
            b[i] = char((v >> (24 - 8 * i)) & 0xFF);
        return b;
    };
    auto exth = [&](quint32 type, const QByteArray &value) { return be32(type) + be32(quint32(8 + value.size())) + value; };
    const QByteArray records = exth(100, QStringLiteral("Елин Пелин").toUtf8())
                               + exth(503, QStringLiteral("Гераците").toUtf8())
                               + exth(104, "9780306406157") + exth(106, "1911-01-01");
    const QByteArray exthBlock = "EXTH" + be32(quint32(12 + records.size())) + be32(4) + records;

    const int rec0 = 96; // запис 0 започва веднага след заглавието на PalmDB
    QByteArray mobiHeader = "MOBI" + be32(232); // 232 = дължина на MOBI заглавието
    mobiHeader += QByteArray(232 - 8, '\0');
    QByteArray file(rec0, '\0');
    file.replace(60, 8, "BOOKMOBI");
    file.replace(78, 4, be32(rec0)); // отместването на запис 0
    QByteArray record0 = QByteArray(16, '\0') + mobiHeader; // 16 байта PalmDOC + MOBI
    record0.replace(28, 4, be32(65001)); // кодиране UTF-8
    record0.replace(128, 4, be32(0x40)); // има EXTH
    file += record0 + exthBlock;         // EXTH е веднага след MOBI заглавието
    const QString path = write("g.mobi", file);
    QVERIFY(EditionFormat::contentMatches("mobi", path, nullptr));
    const EBookMetadata m = EBookMetadataReader::read(path, "mobi");
    QCOMPARE(m.title, QStringLiteral("Гераците"));
    QCOMPARE(m.author, QStringLiteral("Елин Пелин"));
    QCOMPARE(m.isbn, QStringLiteral("9780306406157"));
    QCOMPARE(m.year, 1911);
}

void TestEditions::fileNameFallback_data()
{
    QTest::addColumn<QString>("name");
    QTest::addColumn<QString>("title");
    QTest::addColumn<QString>("author");
    QTest::newRow("автор - заглавие") << "Иван Вазов - Под игото.txt" << "Под игото" << "Иван Вазов";
    QTest::newRow("долни черти") << "Lekcii_po_fizika.doc" << "Lekcii po fizika" << "";
    QTest::newRow("тире в думата") << "Анти-Дюринг.cbz" << "Анти-Дюринг" << "";
}

void TestEditions::fileNameFallback()
{
    QFETCH(QString, name);
    QFETCH(QString, title);
    QFETCH(QString, author);
    const QString format = EditionFormat::fromFileName(name);
    const EBookMetadata m = EBookMetadataReader::read(write(name, "x"), format);
    QCOMPARE(m.title, title);
    QCOMPARE(m.author, author);
}

// --- хранилище ---------------------------------------------------------

void TestEditions::storeUsesHashAsName()
{
    const QString source = write("Моята книга.txt", "съдържание");
    const QString sha = FileStore::sha256Of(source);
    QCOMPARE(sha.size(), 64);
    FileStore store(m_storeRoot);
    QVERIFY(store.store(source, sha, "txt", nullptr));
    const QString path = store.pathFor(sha, "txt");
    QVERIFY(path.endsWith(sha.left(2) + "/" + sha + ".txt"));
    {
        QFile f(path); // затваря се в края на блока - под Windows отворен файл не може да се изтрие
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), QStringLiteral("съдържание").toUtf8());
    }
    QVERIFY(store.remove(sha, "txt"));
    QVERIFY(!QFile::exists(path));
}

void TestEditions::pathForRejectsTraversal()
{
    FileStore store(m_storeRoot);
    QVERIFY(store.pathFor("../../windows/system32", "txt").isEmpty());
    QVERIFY(store.pathFor(QString(64, 'a'), "../x").isEmpty());
    QVERIFY(store.pathFor(QString(64, 'G'), "txt").isEmpty()); // не е шестнадесетично
    QVERIFY(!store.pathFor(QString(64, 'a'), "pdf").isEmpty());
}

// --- EditionRepository -------------------------------------------------

void TestEditions::prepareReadsMetadata()
{
    EditionRepository repo{FileStore(m_storeRoot)};
    QString error;
    const auto e = repo.prepareFromFile(makeEpub(), &error);
    QVERIFY2(e, qPrintable(error));
    QCOMPARE(e->title, QStringLiteral("Под игото"));
    QCOMPARE(e->format, QStringLiteral("epub"));
    QCOMPARE(e->fileName, QStringLiteral("book.epub"));
    QVERIFY(e->fileSize > 0);
    QCOMPARE(e->sha256.size(), 64);
    QCOMPARE(e->id, 0); // нищо не е записано
    QVERIFY(repo.search({}).isEmpty());
}

void TestEditions::insertCopiesFileAndSaves()
{
    EditionRepository repo{FileStore(m_storeRoot)};
    const QString source = makeEpub();
    QString error;
    auto e = repo.prepareFromFile(source, &error);
    QVERIFY2(e, qPrintable(error));
    QVERIFY2(repo.insert(*e, source, &error), qPrintable(error));
    QVERIFY(e->id > 0);
    QVERIFY(QFile::exists(repo.filePath(*e)));
    QVERIFY(QFile::remove(source)); // оригиналът може да се изтрие - има копие
    const auto saved = repo.findById(e->id);
    QVERIFY(saved);
    QCOMPARE(saved->title, QStringLiteral("Под игото"));
    QCOMPARE(saved->addedOn, QDate::currentDate());
    QVERIFY(repo.verifyFile(*saved, &error));
}

void TestEditions::sameFileTwiceIsRejected()
{
    EditionRepository repo{FileStore(m_storeRoot)};
    const QString a = write("a.txt", "една и съща книга");
    const QString b = write("копие с друго име.txt", "една и съща книга");
    auto e = repo.prepareFromFile(a, nullptr);
    QVERIFY(repo.insert(*e, a, nullptr));
    QString error;
    QVERIFY(!repo.prepareFromFile(b, &error));
    QVERIFY2(error.contains(QStringLiteral("вече е качен")), qPrintable(error));
    Edition again = *e;
    QVERIFY(!repo.insert(again, b, &error));
}

void TestEditions::renamedFileIsRejected()
{
    EditionRepository repo{FileStore(m_storeRoot)};
    QString error;
    QVERIFY(!repo.prepareFromFile(write("fake.pdf", "MZ this is a program"), &error));
    QVERIFY2(error.contains("PDF"), qPrintable(error));
    QVERIFY(!repo.prepareFromFile(write("run.exe", "MZ"), &error));
    QVERIFY(error.contains(QStringLiteral("позволените")));
}

void TestEditions::validate_data()
{
    QTest::addColumn<QString>("title");
    QTest::addColumn<int>("year");
    QTest::addColumn<QString>("isbn");
    QTest::addColumn<QString>("format");
    QTest::addColumn<bool>("ok");
    QTest::newRow("минимално") << "Заглавие" << 0 << "" << "pdf" << true;
    QTest::newRow("пълно") << "Заглавие" << 2020 << "978-0-306-40615-7" << "epub" << true;
    QTest::newRow("без заглавие") << "  " << 0 << "" << "pdf" << false;
    QTest::newRow("бъдеща година") << "X" << QDate::currentDate().year() + 1 << "" << "pdf" << false;
    QTest::newRow("твърде стара") << "X" << 1200 << "" << "pdf" << false;
    QTest::newRow("грешен ISBN") << "X" << 0 << "978-0-306-40615-8" << "pdf" << false;
    QTest::newRow("непознат формат") << "X" << 0 << "" << "exe" << false;
}

void TestEditions::validate()
{
    QFETCH(QString, title);
    QFETCH(int, year);
    QFETCH(QString, isbn);
    QFETCH(QString, format);
    QFETCH(bool, ok);
    Edition e;
    e.title = title;
    e.year = year;
    e.isbn = isbn;
    e.format = format;
    QString error;
    QCOMPARE(EditionRepository::validate(e, &error), ok);
    QCOMPARE(error.isEmpty(), ok);
}

void TestEditions::searchByTextCategoryAndFormat()
{
    EditionRepository repo{FileStore(m_storeRoot)};
    const int textbooks = CategoryRepository().all().first().id;
    const QStringList names{"Иван Вазов - Под игото.txt", "Елин Пелин - Гераците.txt", "Физика.txt"};
    for (int i = 0; i < names.size(); ++i) {
        const QString path = write(names[i], names[i].toUtf8());
        auto e = repo.prepareFromFile(path, nullptr);
        QVERIFY(e);
        e->categoryId = i == 2 ? textbooks : 0;
        QVERIFY(repo.insert(*e, path, nullptr));
    }
    QCOMPARE(repo.search({}).size(), 3);
    QCOMPARE(repo.search({QStringLiteral("ВАЗОВ"), 0, {}}).size(), 1); // кирилица, без значение от главни/малки
    QCOMPARE(repo.search({{}, textbooks, {}}).first().edition.title, QStringLiteral("Физика"));
    QCOMPARE(repo.search({{}, 0, "pdf"}).size(), 0);
    QCOMPARE(repo.search({QStringLiteral("Гераците.txt"), 0, {}}).size(), 1); // и по име на файла
    // Подредени по заглавие
    QCOMPARE(repo.search({}).first().edition.title, QStringLiteral("Гераците"));
}

void TestEditions::updateChangesDataOnly()
{
    EditionRepository repo{FileStore(m_storeRoot)};
    const QString path = makeEpub();
    auto e = repo.prepareFromFile(path, nullptr);
    QVERIFY(repo.insert(*e, path, nullptr));
    e->title = QStringLiteral("Под игото (ново издание)");
    e->sha256 = QString(64, 'a'); // опит за подмяна на файла - не трябва да се запише
    QString error;
    QVERIFY2(repo.update(*e, &error), qPrintable(error));
    const auto saved = repo.findById(e->id);
    QCOMPARE(saved->title, QStringLiteral("Под игото (ново издание)"));
    QVERIFY(saved->sha256 != QString(64, 'a'));
    e->id = 999;
    QVERIFY(!repo.update(*e, &error));
}

void TestEditions::removeDeletesFile()
{
    EditionRepository repo{FileStore(m_storeRoot)};
    const QString path = write("x.txt", "текст");
    auto e = repo.prepareFromFile(path, nullptr);
    QVERIFY(repo.insert(*e, path, nullptr));
    const QString stored = repo.filePath(*e);
    QVERIFY(QFile::exists(stored));
    QVERIFY(repo.remove(e->id, nullptr));
    QVERIFY(!QFile::exists(stored));
    QVERIFY(!repo.findById(e->id));
    QVERIFY(!repo.remove(e->id, nullptr));
}

void TestEditions::verifyDetectsChangedFile()
{
    EditionRepository repo{FileStore(m_storeRoot)};
    const QString path = write("y.txt", "оригинал");
    auto e = repo.prepareFromFile(path, nullptr);
    QVERIFY(repo.insert(*e, path, nullptr));
    {
        QFile f(repo.filePath(*e));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("подменен");
    }
    QString error;
    QVERIFY(!repo.verifyFile(*e, &error));
    QVERIFY(error.contains(QStringLiteral("променен")));
    QFile::remove(repo.filePath(*e));
    QVERIFY(!repo.verifyFile(*e, &error));
    QVERIFY(error.contains(QStringLiteral("липсва")));
}

void TestEditions::categoryWithEditionCannotBeDeleted()
{
    EditionRepository repo{FileStore(m_storeRoot)};
    const Category category = CategoryRepository().all().first();
    const QString path = write("z.txt", "текст");
    auto e = repo.prepareFromFile(path, nullptr);
    e->categoryId = category.id;
    QVERIFY(repo.insert(*e, path, nullptr));
    QString error;
    QVERIFY(!CategoryRepository().remove(category.id, &error));
    bool counted = false;
    for (const CategoryListItem &item : CategoryRepository().allWithCounts())
        if (item.category.id == category.id)
            counted = item.materialCount == 1;
    QVERIFY(counted);
}

void TestEditions::summaryIsSavedAndReplaced()
{
    EditionRepository repo{FileStore(m_storeRoot)};
    const QString path = makeEpub();
    auto e = repo.prepareFromFile(path, nullptr);
    QVERIFY(repo.insert(*e, path, nullptr));
    const EditionSummaryRepository summaries;
    QVERIFY(!summaries.find(e->id));

    QString error;
    EditionSummary s;
    s.text = QStringLiteral("  Роман за живота в малък град.  ");
    s.model = QStringLiteral("test/model:free");
    s.sources = {{QStringLiteral("Уикипедия"), QStringLiteral("https://bg.wikipedia.org/wiki/X")},
                 {QStringLiteral("Описание в каталога"), {}}};
    QVERIFY2(summaries.save(e->id, s, &error), qPrintable(error));
    auto saved = summaries.find(e->id);
    QCOMPARE(saved->text, QStringLiteral("Роман за живота в малък град."));
    QCOMPARE(saved->model, s.model);
    QCOMPARE(saved->createdOn, QDate::currentDate());
    QCOMPARE(saved->sources.size(), 2);
    QCOMPARE(saved->sources.at(0).url, s.sources.at(0).url); // редът се пази
    QVERIFY(saved->sources.at(1).url.isEmpty());

    s.text = QStringLiteral("Ново резюме.");
    s.sources = {};
    QVERIFY(summaries.save(e->id, s, nullptr));
    QCOMPARE(summaries.find(e->id)->text, s.text);
    QCOMPARE(summaries.find(e->id)->sources.size(), 0); // старите източници не остават

    // Празно резюме или несъществуваща книга: старото не се губи.
    s.text = QStringLiteral(" ");
    QVERIFY(!summaries.save(e->id, s, &error));
    QCOMPARE(summaries.find(e->id)->text, QStringLiteral("Ново резюме."));
    s.text = QStringLiteral("x");
    QVERIFY(!summaries.save(999, s, &error));

    QVERIFY(summaries.remove(e->id, nullptr));
    QVERIFY(!summaries.find(e->id));
    QVERIFY(summaries.remove(e->id, nullptr)); // няма какво да се трие - не е грешка
}

// Сменено заглавие или автор: резюмето може да е за друга книга.
void TestEditions::summaryBelongsToItsBook()
{
    EditionRepository repo{FileStore(m_storeRoot)};
    const QString path = makeEpub();
    auto e = repo.prepareFromFile(path, nullptr);
    QVERIFY(repo.insert(*e, path, nullptr));
    const EditionSummaryRepository summaries;
    const EditionSummary s{QStringLiteral("Роман."), {{QStringLiteral("Уикипедия"), QStringLiteral("https://x")}}, {}, {}};
    QVERIFY(summaries.save(e->id, s, nullptr));

    e->description = QStringLiteral("ново описание");
    e->categoryId = CategoryRepository().all().first().id;
    e->title += QLatin1Char(' '); // само интервал - заглавието е същото
    QVERIFY(repo.update(*e, nullptr));
    QVERIFY(summaries.find(e->id));
    e->author = QStringLiteral("Друг автор");
    QVERIFY(repo.update(*e, nullptr));
    QVERIFY(!summaries.find(e->id));

    // Изтрита книга: и резюмето, и източниците му изчезват.
    QVERIFY(summaries.save(e->id, s, nullptr));
    QVERIFY(repo.remove(e->id, nullptr));
    QSqlQuery left(QStringLiteral("SELECT (SELECT COUNT(*) FROM edition_summaries) + (SELECT COUNT(*) FROM edition_summary_sources)"));
    QVERIFY(left.next());
    QCOMPARE(left.value(0).toInt(), 0);
}

QTEST_GUILESS_MAIN(TestEditions)
#include "tst_editions.moc"
