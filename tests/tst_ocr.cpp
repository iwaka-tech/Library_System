// Тестове за OCR: анализ на изхода на Tesseract, познаване на данните от
// корица и (ако Tesseract е инсталиран) истинско разпознаване на
// изображение, нарисувано от самия тест.

#include "ocr.h"
#include "searchablepdf.h"

#include <QFont>
#include <QImage>
#include <QPainter>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

#include <atomic>

class TestOcr : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void parseTsvGroupsWordsIntoLines();
    void choosesBetweenTheTwoReadings();
    void loneLettersThatAreNotWords();
    void settlesCapitalOrSmall();
    void widensBrokenPlace();
    void boxesFitTheLetters();
    void parseTsvSkipsUncertainWords();
    void guessTitleAuthorIsbnYear();
    void guessTitleOnTwoLines();
    void guessIgnoresInvalidIsbn();
    void guessEmpty();
    void realRecognition_data();
    void realRecognition();
    void readsListOfPlaces_data();
    void readsListOfPlaces();
    void dictionaryIsSavedForNextTime();
    void stopsWhenAsked();
    void prefersTesseractNextToTheProgram();
    void realSearchablePdf();

private:
    static QString tsvWord(int block, int line, int top, int height, const QString &text, int conf = 95);
    static QImage drawCover(const QString &title);
    static QString savedDictionary(const QString &language);
    QTemporaryDir m_dir;
};

QString TestOcr::tsvWord(int block, int line, int top, int height, const QString &text, int conf)
{
    // level page block par line word left top width height conf text
    return QStringLiteral("5\t1\t%1\t1\t%2\t1\t10\t%3\t100\t%4\t%5\t%6\n")
        .arg(block).arg(line).arg(top).arg(height).arg(conf).arg(text);
}

void TestOcr::initTestCase()
{
    // Настройките и кешът на теста са отделно от тези на истинската програма.
    QStandardPaths::setTestModeEnabled(true);
    // Речникът се вади наново от Tesseract - както при първото пускане на програмата.
    QFile::remove(savedDictionary(QStringLiteral("bul")));
}

QString TestOcr::savedDictionary(const QString &language)
{
    return QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/ocr-words/%1.txt").arg(language);
}

// Двата модела на Tesseract бъркат различни неща: "bul" не знае знака %, а
// "eng" вижда кирилицата като латиница. Изборът трябва да вземе вярното.
void TestOcr::choosesBetweenTheTwoReadings()
{
    const auto word = [](int x, const QString &text, double confidence) {
        OcrWord w;
        w.text = text;
        w.confidence = confidence;
        w.box = QRect(x, 10, 80, 20);
        return w;
    };
    const QList<OcrWord> bul = {word(0, "се", 92), word(100, "7096", 80), word(200, "5", 95), word(300, "те", 60),
                                word(400, "отпочивка", 90), word(500, "Рзеи4отопаз", 20)};
    const QList<OcrWord> eng = {word(0, "ce", 95), word(100, "70%", 93), word(200, "5", 95), word(300, "mg", 94),
                                word(400, "OTNOYMBKA", 40), word(500, "Pseudomonas", 96)};
    const WordList bulgarianWords(QStringLiteral("се\nте\nот\nпочивка").toUtf8());
    const WordList englishWords(QByteArray("ce\nmg\npseudomonas"));
    QVERIFY(bulgarianWords.contains(QStringLiteral("Почивка")));
    QVERIFY(!bulgarianWords.contains(QStringLiteral("почив")));

    QStringList texts;
    for (const OcrWord &w : OcrWords::choose(bul, eng, bulgarianWords, englishWords))
        texts << w.text;
    QCOMPARE(texts, QStringList({QStringLiteral("се"), QStringLiteral("70%"), QStringLiteral("5"), QStringLiteral("mg"),
                                 QStringLiteral("отпочивка"), QStringLiteral("Pseudomonas")}));
}

// "й" и "о" сами за себе си не са думи: това са "ѝ" и нула.
void TestOcr::loneLettersThatAreNotWords()
{
    const auto read = [](const QStringList &line) {
        QList<OcrWord> words;
        for (const QString &text : line) {
            OcrWord w;
            w.text = text;
            w.confidence = 90;
            w.box = QRect(100 * int(words.size()), 10, 80, 20);
            words << w;
        }
        QStringList texts;
        for (const OcrWord &w : OcrWords::choose(words, {}))
            texts << w.text;
        return texts.join(QLatin1Char(' '));
    };
    QCOMPARE(read({"каза", "й,", "че"}), QStringLiteral("каза ѝ, че"));
    QCOMPARE(read({"от", "о", "до", "14"}), QStringLiteral("от 0 до 14"));
    QCOMPARE(read({"от", "14", "до", "о."}), QStringLiteral("от 14 до 0."));
    QCOMPARE(read({"о", "първо"}), QStringLiteral("о първо")); // в началото на реда е точка от списък
    QCOMPARE(read({"точка", "о)"}), QStringLiteral("точка о)"));
    QCOMPARE(read({"О,", "колко"}), QStringLiteral("О, колко"));
}

// В "ИЗВОДИ" всички букви изглеждат като малките и Tesseract записва и двете.
void TestOcr::settlesCapitalOrSmall()
{
    const auto word = [](const QString &text, int line) {
        OcrWord w;
        w.text = text;
        w.confidence = 25; // при колебание увереността е ниска
        w.line = line;
        return w;
    };
    const WordList dictionary(QStringLiteral("изводи\nпод\nигото\nтютюн\nранна\nдете").toUtf8());
    const QList<OcrWord> read = {word(QStringLiteral("извоДди"), 0), word(QStringLiteral("ТтюЮютюн."), 1),
                                 word(QStringLiteral("поДд"), 2), word(QStringLiteral("игото"), 2), // целият ред е с главни
                                 word(QStringLiteral("ранна"), 3),  // истинска двойна буква
                                 word(QStringLiteral("Ддете"), 4),  // по "е" личи, че е с малки букви
                                 word(QStringLiteral("Аахен"), 5)}; // няма я в речника - не се пипа
    QStringList texts;
    for (const OcrWord &w : OcrWords::choose(read, {}, dictionary))
        texts << w.text;
    QCOMPARE(texts, QStringList({QStringLiteral("ИЗВОДИ"), QStringLiteral("ТЮТЮН."), QStringLiteral("ПОД"), QStringLiteral("ИГОТО"),
                                 QStringLiteral("ранна"), QStringLiteral("Дете"), QStringLiteral("Аахен")}));
}

// Размазано "200" в "с 200 ml": буквите са познати, но мястото е колкото точка.
void TestOcr::widensBrokenPlace()
{
    const auto word = [](const QString &text, const QRect &box, int line = 0) {
        OcrWord w;
        w.text = text;
        w.confidence = 90;
        w.box = box;
        w.line = line;
        return w;
    };
    const QRect letter(1030, 383, 15, 19), unit(1133, 374, 41, 28);
    QList<OcrWord> read = OcrWords::choose({word(QStringLiteral("с"), letter), word(QStringLiteral("259"), QRect(1096, 385, 8, 9)),
                                            word(QStringLiteral("ml"), unit)}, {});
    QCOMPARE(read[0].box, letter); // останалите места не се пипат
    QCOMPARE(read[2].box, unit);
    QVERIFY(read[1].box.left() > letter.right() && read[1].box.left() < 1060);
    QVERIFY(read[1].box.right() < unit.left() && read[1].box.right() > 1115);
    QCOMPARE(read[1].box.top(), 374);

    // Съседната дума е чак в другата колона на таблица - мястото не се разтяга дотам.
    read = OcrWords::choose({word(QStringLiteral("доза"), QRect(100, 100, 60, 20)), word(QStringLiteral("5mg"), QRect(190, 105, 5, 8)),
                             word(QStringLiteral("дневно"), QRect(900, 100, 90, 20))}, {});
    QVERIFY(read[1].box.width() >= 30 && read[1].box.width() <= 40);
    QVERIFY(read[1].box.contains(QPoint(192, 108)));

    // Тесните думи с нормално място остават, както са прочетени.
    const QRect narrow(300, 100, 8, 20);
    read = OcrWords::choose({word(QStringLiteral("2019"), QRect(240, 100, 45, 20)), word(QStringLiteral("г."), narrow),
                             word(QStringLiteral("всеки"), QRect(330, 100, 60, 20))}, {});
    QCOMPARE(read[1].box, narrow);
}

void TestOcr::boxesFitTheLetters()
{
    QImage page(600, 200, QImage::Format_Grayscale8);
    page.fill(230);
    QPainter painter(&page);
    const auto draw = [&painter](const QRect &place) { // "букви": черта през всеки 8 точки
        for (int x = place.left(); x <= place.right(); x += 8)
            painter.fillRect(x, place.top(), 4, place.height(), QColor(40, 40, 40));
    };
    const QRect first(50, 60, 100, 14), second(170, 60, 84, 14), third(270, 60, 60, 20);
    draw(first);
    draw(QRect(60, 40, 12, 4)); // опашка на буква от горния ред
    draw(second);
    draw(QRect(178, 55, 12, 3)); // чертата над "й" - тя е част от думата
    draw(third);
    painter.end();

    QList<OcrWord> words;
    const auto add = [&words](const QRect &box, int line) {
        OcrWord w;
        w.box = box;
        w.line = line;
        words << w;
    };
    const QRect empty(400, 120, 50, 30);
    add(QRect(50, 38, 280, 40), 0); // висока колкото реда и дълга до края му
    add(QRect(168, 50, 95, 30), 0);
    add(third, 0); // точната рамка не се пипа
    add(empty, 1); // и тази, в която няма нищо
    Ocr::fitToInk(&words, page);
    QCOMPARE(words[0].box, first);
    QCOMPARE(words[1].box, QRect(168, 55, 86, 19));
    QCOMPARE(words[2].box, third);
    QCOMPARE(words[3].box, empty);
}

void TestOcr::parseTsvGroupsWordsIntoLines()
{
    const QString tsv = QStringLiteral("level\tpage_num\tblock_num\tpar_num\tline_num\tword_num\tleft\ttop\twidth\theight\tconf\ttext\n")
                        + tsvWord(2, 1, 300, 20, "Иван") + tsvWord(2, 1, 302, 22, "Вазов")
                        + tsvWord(1, 1, 50, 60, "ПОД") + tsvWord(1, 1, 52, 58, "ИГОТО")
                        + QStringLiteral("4\t1\t1\t1\t1\t0\t10\t50\t300\t60\t-1\t\n"); // ред (level 4) - пропуска се
    const QList<OcrLine> lines = Ocr::linesOf(OcrWords::parse(tsv));
    QCOMPARE(lines.size(), 2);
    QCOMPARE(lines[0].text, QStringLiteral("ПОД ИГОТО")); // подредени отгоре надолу
    QCOMPARE(lines[0].height, 60);
    QCOMPARE(lines[1].text, QStringLiteral("Иван Вазов"));
    QCOMPARE(lines[1].top, 300);
}

void TestOcr::parseTsvSkipsUncertainWords()
{
    const QList<OcrLine> lines = Ocr::linesOf(
        OcrWords::parse(tsvWord(1, 1, 10, 20, "Заглавие") + tsvWord(1, 1, 10, 20, "~#", 12)));
    QCOMPARE(lines.size(), 1);
    QCOMPARE(lines[0].text, QStringLiteral("Заглавие"));
}

void TestOcr::guessTitleAuthorIsbnYear()
{
    const QList<OcrLine> lines = {
        {QStringLiteral("БЪЛГАРСКА КЛАСИКА"), 18, 10},
        {QStringLiteral("Иван Вазов"), 30, 60},
        {QStringLiteral("ПОД"), 70, 150},
        {QStringLiteral("ИГОТО"), 68, 230},
        {QStringLiteral("роман"), 20, 320},
        {QStringLiteral("София, 2019"), 16, 900},
        {QStringLiteral("ISBN 978-0-306-40615-7"), 14, 950},
    };
    const CoverGuess g = Ocr::guessFromCover(lines);
    QCOMPARE(g.title, QStringLiteral("ПОД ИГОТО"));
    QCOMPARE(g.author, QStringLiteral("Иван Вазов"));
    QCOMPARE(g.isbn, QStringLiteral("9780306406157"));
    QCOMPARE(g.year, 2019);
    QVERIFY(g.fullText.contains(QStringLiteral("роман")));
}

// Двата реда са с еднакъв шрифт, но с различна височина в пиксели: в "на
// човека" няма високи букви, а "Ц" и "Д" имат опашка надолу.
void TestOcr::guessTitleOnTwoLines()
{
    CoverGuess g = Ocr::guessFromCover({{QStringLiteral("Анатомия"), 52, 100}, {QStringLiteral("на човека"), 37, 180},
                                        {QStringLiteral("учебник за медицински сестри"), 33, 300}});
    QCOMPARE(g.title, QStringLiteral("Анатомия на човека")); // подзаглавието е с двойно по-малък шрифт
    g = Ocr::guessFromCover({{QStringLiteral("ВЕТЕРИНАРНА"), 74, 100}, {QStringLiteral("МЕДИЦИНА"), 95, 200}});
    QCOMPARE(g.title, QStringLiteral("ВЕТЕРИНАРНА МЕДИЦИНА"));
}

void TestOcr::guessIgnoresInvalidIsbn()
{
    const CoverGuess g = Ocr::guessFromCover({{QStringLiteral("Заглавие"), 40, 0},
                                              {QStringLiteral("ISBN 978-0-306-40615-8"), 10, 50}, // грешна контролна цифра
                                              {QStringLiteral("тел. 0888 123 456"), 10, 60}});
    QVERIFY(g.isbn.isEmpty());
    QCOMPARE(g.title, QStringLiteral("Заглавие"));
    QVERIFY(g.author.isEmpty()); // няма ред, който да прилича на име
}

void TestOcr::guessEmpty()
{
    const CoverGuess g = Ocr::guessFromCover({});
    QVERIFY(g.title.isEmpty() && g.author.isEmpty() && g.isbn.isEmpty());
    QCOMPARE(g.year, 0);
}

QImage TestOcr::drawCover(const QString &title)
{
    QImage image(1200, 1600, QImage::Format_RGB32);
    image.fill(Qt::white);
    QPainter p(&image);
    p.setPen(Qt::black);
    QFont font(QStringLiteral("Arial"));
    font.setPixelSize(48);
    p.setFont(font);
    p.drawText(QRect(0, 150, 1200, 80), Qt::AlignCenter, QStringLiteral("Иван Вазов"));
    font.setPixelSize(80);
    p.setFont(font);
    p.drawText(QRect(0, 400, 1200, 160), Qt::AlignCenter, title);
    font.setPixelSize(36);
    p.setFont(font);
    p.drawText(QRect(0, 1400, 1200, 60), Qt::AlignCenter, QStringLiteral("ISBN 978-0-306-40615-7"));
    return image;
}

void TestOcr::realRecognition_data()
{
    QTest::addColumn<QString>("title");
    QTest::newRow("главни и малки букви") << QStringLiteral("Под игото");
    QTest::newRow("само главни букви") << QStringLiteral("ВЕТЕРИНАРНА МЕДИЦИНА");
}

void TestOcr::realRecognition()
{
    if (Ocr::findTesseract().isEmpty())
        QSKIP("Tesseract не е инсталиран на този компютър");
    QFETCH(QString, title);
    QString error;
    const auto words = Ocr::readWords(drawCover(title), Ocr::Light::Even, &error);
    QVERIFY2(words, qPrintable(error));
    const CoverGuess g = Ocr::guessFromCover(Ocr::linesOf(*words));
    QCOMPARE(g.title, title);
    QCOMPARE(g.author, QStringLiteral("Иван Вазов"));
    QCOMPARE(g.isbn, QStringLiteral("9780306406157"));
}

void TestOcr::readsListOfPlaces_data()
{
    QTest::addColumn<int>("letters"); // големина на шрифта
    QTest::addColumn<int>("pitch");   // от ред до ред
    QTest::newRow("дребен шрифт") << 18 << 50;
    QTest::newRow("лист, по-висок от допустимото") << 60 << 8000; // Tesseract приема най-много 32 767 точки
}

// Подминатите места, наредени едно под друго: числа и отделни думи.
void TestOcr::readsListOfPlaces()
{
    if (Ocr::findTesseract().isEmpty())
        QSKIP("Tesseract не е инсталиран на този компютър");
    QFETCH(int, letters);
    QFETCH(int, pitch);
    const QStringList texts{QStringLiteral("5"), QStringLiteral("2600"), QStringLiteral("Важно!"), QStringLiteral("Лекарство"), QStringLiteral("17")};
    QImage list(letters * 8, int(texts.size()) * pitch, QImage::Format_Grayscale8);
    list.fill(Qt::white);
    QPainter p(&list);
    QFont font(QStringLiteral("Times New Roman"));
    font.setPixelSize(letters);
    p.setFont(font);
    for (int i = 0; i < texts.size(); ++i)
        p.drawText(QRect(letters, i * pitch, list.width(), pitch), Qt::AlignVCenter, texts[i]);
    p.end();
    QString error;
    const auto words = Ocr::readWords(list, Ocr::Light::Even, &error, nullptr, Ocr::Layout::Lines);
    QVERIFY2(words, qPrintable(error));
    QCOMPARE(words->size(), texts.size());
    for (int i = 0; i < texts.size(); ++i) {
        QCOMPARE(words->at(i).text, texts[i]);
        QVERIFY(QRect(0, i * pitch, list.width(), pitch).contains(words->at(i).box)); // в точките на листа, а не на увеличения
    }
}

void TestOcr::dictionaryIsSavedForNextTime()
{
    const QDir folder = QFileInfo(Ocr::findTesseract()).dir();
    if (Ocr::findTesseract().isEmpty() || !folder.exists(QStringLiteral("combine_tessdata.exe"))
        || !folder.exists(QStringLiteral("dawg2wordlist.exe")))
        QSKIP("Няма ги помощните програми на Tesseract - чете се без речник");
    QVERIFY(Ocr::readWords(drawCover(QStringLiteral("Под игото")), Ocr::Light::Even, nullptr)); // първото четене зарежда речника
    QFile file(savedDictionary(QStringLiteral("bul")));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const WordList words(file.readAll());
    QVERIFY(words.size() > 50000);
    QVERIFY(words.contains(QStringLiteral("библиотека")));
    QVERIFY(!words.contains(QStringLiteral("билбиотека")));
    // Същият речник потвърждава и думите на мрежата - и българските, и английските.
    QVERIFY(Ocr::isKnownWord(QStringLiteral("„Библиотека“,")));
    QVERIFY(Ocr::isKnownWord(QStringLiteral("library")));
    QVERIFY(!Ocr::isKnownWord(QStringLiteral("билбиотека")));
}

// В готовата папка Tesseract е до програмата. Ползва се той, дори на
// компютъра да има и друг: само за него е сигурно, че е с български език.
void TestOcr::prefersTesseractNextToTheProgram()
{
    const QDir program(m_dir.path());
    const QString own = program.filePath(QStringLiteral("tesseract/tesseract.exe"));
    QVERIFY(Ocr::findTesseract(program.path()) != own); // още го няма
    QVERIFY(program.mkpath(QStringLiteral("tesseract")));
    QFile file(own);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.close();
    QCOMPARE(Ocr::findTesseract(program.path()), own);
}

// Библиотекарят е махнал страницата, докато се чете: Tesseract се спира.
void TestOcr::stopsWhenAsked()
{
    if (Ocr::findTesseract().isEmpty())
        QSKIP("Tesseract не е инсталиран на този компютър");
    QImage page(1240, 1754, QImage::Format_RGB32); // пълна страница - чете се около 2 секунди
    page.fill(Qt::white);
    QPainter p(&page);
    QFont times(QStringLiteral("Times New Roman"));
    times.setPixelSize(30);
    p.setFont(times);
    for (int y = 120; y < 1650; y += 38)
        p.drawText(110, y, QStringLiteral("Пулсът се отчита за една минута, а резултатът се записва веднага."));
    p.end();
    const std::atomic_bool stop = true;
    QString error;
    QVERIFY(!Ocr::readWords(page, Ocr::Light::Even, &error, &stop));
    QCOMPARE(error, QStringLiteral("Разпознаването е прекъснато."));
}

// Целият път: снимка -> думи -> PDF, в който се търси на кирилица.
void TestOcr::realSearchablePdf()
{
    if (Ocr::findTesseract().isEmpty())
        QSKIP("Tesseract не е инсталиран на този компютър");
    QString error;
    const QByteArray font = Ocr::invisibleFont(&error);
    QVERIFY2(!font.isEmpty(), qPrintable(error));
    QImage page(1240, 1000, QImage::Format_RGB32);
    page.fill(Qt::white);
    QPainter p(&page);
    QFont times(QStringLiteral("Times New Roman"));
    times.setPixelSize(34);
    p.setFont(times);
    p.drawText(page.rect().adjusted(120, 120, -120, -120), Qt::TextWordWrap, QStringLiteral(
        "Пулсът се отчита за една минута. Резултатът се записва веднага в картона на пациента, "
        "а ако ударите са неравномерни, лекарят се уведомява."));
    p.end();
    const auto words = Ocr::readWords(page, Ocr::Light::Even, &error);
    QVERIFY2(words, qPrintable(error));

    const QString path = m_dir.filePath(QStringLiteral("книга с интервали.pdf"));
    SearchablePdf pdf(path, font);
    QVERIFY(pdf.addPage(page, *words));
    QVERIFY2(pdf.finish(), qPrintable(pdf.errorString()));

    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray data = file.readAll();
    // Текстът е първият компресиран поток след снимката (DCTDecode).
    const qsizetype at = data.indexOf("/FlateDecode", data.indexOf("/DCTDecode"));
    const qsizetype start = data.indexOf("stream\n", at) + 7, end = data.indexOf("\nendstream", start);
    const QByteArray text = qUncompress(QByteArray("\0\1\0\0", 4) + data.mid(start, end - start));
    // Буквите "с" и "е" изглеждат еднакво на кирилица и на латиница. Ако "се"
    // е записано с латински, търсенето в PDF файла не го намира.
    QCOMPARE(text.count("<04410435"), 3); // "се" в UTF-16, на кирилица
    QCOMPARE(text.count("<00630065"), 0); // и нито веднъж на латиница
}

QTEST_MAIN(TestOcr)
#include "tst_ocr.moc"
