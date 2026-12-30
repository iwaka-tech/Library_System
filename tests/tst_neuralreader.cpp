// Тестове за втория прочит с невронната мрежа. Стъпките преди и след мрежата
// са чисти функции и се проверяват с направени на ръка данни, а накрая
// истинската мрежа чете нарисуван текст.

#include "neuralreader.h"

#include <QFontMetrics>
#include <QPainter>
#include <QTemporaryDir>
#include <QtTest>

#include <cmath>

class TestNeuralReader : public QObject
{
    Q_OBJECT

private slots:
    void joinsLettersIntoWords();
    void splitsWhereSomethingIsJumpedOver();
    void knowsTheLeastCertainLetter();
    void cutsTheLineIntoPieces();
    void scalesThePieceForTheNetwork();
    void explainsWhatIsMissing();
    void readsRenderedText();
    void readsInTheOrderOfThePage();
    void refusesLettersFromAnotherModel();
    void stopsWhenThePageIsRemoved();

private:
    static QString copyOfModel(const QTemporaryDir &folder, const QByteArray &letters);
};

namespace {

const QStringList kLetters{"с", "ъ", "р", "ц", "е", "н", "а"};

// Изходът на мрежата за един прочит, записан като текст: по един знак на
// стъпка, "_" = нищо, " " = интервал. Вероятността е chances[стъпка].
Tensor outputFor(const QString &steps, QList<float> chances = {})
{
    const qsizetype choices = kLetters.size() + 2;
    Tensor output{{1, steps.size(), choices}, std::vector<float>(size_t(steps.size() * choices), 0.0f)};
    for (qsizetype i = 0; i < steps.size(); ++i) {
        const QChar c = steps.at(i);
        const qsizetype number = c == '_' ? 0 : c == ' ' ? choices - 1 : kLetters.indexOf(QString(c)) + 1;
        output.values[size_t(i * choices + number)] = chances.value(i, 0.99f);
    }
    return output;
}

NeuralReader::Piece piece(int width)
{
    return {QRect(110, 55, width - 20, 20), QRect(100, 50, width, 30)};
}

OcrWord at(int left, int width, int height = 20)
{
    OcrWord w;
    w.text = QStringLiteral("дума");
    w.box = QRect(left, 100, width, height);
    return w;
}

} // namespace

// Мрежата повтаря буквите, а между две еднакви слага "нищо".
void TestNeuralReader::joinsLettersIntoWords()
{
    const QList<OcrWord> words = NeuralReader::decode(outputFor("_ссъ_ррце__ ран_на_"), kLetters, piece(190));
    QCOMPARE(words.size(), 2);
    QCOMPARE(words[0].text, QStringLiteral("сърце"));
    QCOMPARE(words[1].text, QStringLiteral("ранна")); // истинската двойна буква остава
    // 19 стъпки в 190 точки: всяка стъпка е 10 точки от снимката.
    QVERIFY(words[0].box.left() >= 100 && words[0].box.right() < words[1].box.left());
    QVERIFY(words[1].box.contains(QPoint(100 + 145, 60)));
    QCOMPARE(words[0].box.height(), 20); // височината е на реда, без полетата
    QVERIFY(NeuralReader::decode(outputFor("____"), kLetters, piece(40)).isEmpty());
    QVERIFY(NeuralReader::decode(outputFor("  __ "), kLetters, piece(50)).isEmpty());
}

// Думата е толкова сигурна, колкото най-несигурната ѝ буква, а повтаряната
// буква - колкото в най-ясната си стъпка.
// От "на 36,9 сърца" мрежата вижда само двете думи: върху числото има петно. Ако
// ги слее в една, няма да личи, че е изпуснала нещо.
void TestNeuralReader::splitsWhereSomethingIsJumpedOver()
{
    const QString wide = QStringLiteral("_н____а_"), blot = QStringLiteral("_на______с_ъ_"); // стъпката е 8 точки, а редът е висок 30
    const QList<OcrWord> one = NeuralReader::decode(outputFor(wide), kLetters, piece(int(wide.size()) * 8));
    QCOMPARE(one.size(), 1);
    QCOMPARE(one[0].text, QStringLiteral("на"));
    const QList<OcrWord> two = NeuralReader::decode(outputFor(blot), kLetters, piece(int(blot.size()) * 8));
    QCOMPARE(two.size(), 2);
    QCOMPARE(two[0].text, QStringLiteral("на"));
    QCOMPARE(two[1].text, QStringLiteral("съ"));
    QVERIFY(two[1].box.left() - two[0].box.right() > 30); // петното не е в никоя от двете
}

void TestNeuralReader::knowsTheLeastCertainLetter()
{
    const auto confidence = [](const QString &steps, const QList<float> &chances) {
        return qRound(NeuralReader::decode(outputFor(steps, chances), kLetters, piece(100)).first().confidence);
    };
    QCOMPARE(confidence("сън", {0.9f, 0.6f, 0.8f}), 60);
    QCOMPARE(confidence("съън", {0.9f, 0.6f, 0.95f, 0.8f}), 80);
    QCOMPARE(confidence("сън", {0.9f, 0.8f, 0.5f}), 50); // и последната буква се брои
}

void TestNeuralReader::cutsTheLineIntoPieces()
{
    // 10 думи по 60 точки, височина 20: в едно парче влизат най-много 14 височини = 280 точки.
    QList<OcrWord> line;
    for (int i = 9; i >= 0; --i) // редът на думите няма значение
        line << at(70 * i, 60);
    const QList<NeuralReader::Piece> pieces = NeuralReader::piecesOf(line);
    QCOMPARE(pieces.size(), 3);
    for (const NeuralReader::Piece &p : pieces) {
        QVERIFY(p.words.width() <= 280);
        QVERIFY(p.crop.contains(p.words) && p.crop.height() > p.words.height()); // с малко поле наоколо
    }
    QCOMPARE(pieces.first().words.left(), 0);
    QCOMPARE(pieces.last().words.right(), 70 * 9 + 59);

    // Голямото празно място е между две колони - те не са един текст.
    QCOMPARE(NeuralReader::piecesOf({at(0, 60), at(200, 60)}).size(), 2);
    QCOMPARE(NeuralReader::piecesOf({at(0, 60), at(100, 60)}).size(), 1);
    // Дума, по-дълга от парчето, не се реже.
    QCOMPARE(NeuralReader::piecesOf({at(0, 500)}).size(), 1);
    QVERIFY(NeuralReader::piecesOf({}).isEmpty());
}

void TestNeuralReader::scalesThePieceForTheNetwork()
{
    QImage image(200, 24, QImage::Format_Grayscale8);
    image.fill(Qt::white);
    QPainter(&image).fillRect(0, 0, 100, 24, Qt::black);
    const Tensor input = NeuralReader::inputOf(image);
    QCOMPARE(input.shape, (std::vector<qint64>{1, 3, 48, 400})); // два пъти по-голямо, за да е 48 високо
    QCOMPARE(input.values.size(), size_t(3 * 48 * 400));
    QCOMPARE(input.values[10], -1.0f);  // черно
    QCOMPARE(input.values[390], 1.0f);  // бяло
    QCOMPARE(input.values[size_t(48 * 400 + 10)], -1.0f); // и във втория цвят
}

QString TestNeuralReader::copyOfModel(const QTemporaryDir &folder, const QByteArray &letters)
{
    QFile::copy(NeuralReader::defaultFolder() + QStringLiteral("/model.onnx"), folder.filePath(QStringLiteral("model.onnx")));
    QFile file(folder.filePath(QStringLiteral("letters.txt")));
    return file.open(QIODevice::WriteOnly) && file.write(letters) > 0 ? folder.path() : QString();
}

void TestNeuralReader::explainsWhatIsMissing()
{
    QTemporaryDir folder;
    QString error;
    QVERIFY(!NeuralReader::load(folder.path(), &error));
    QVERIFY(error.contains(QStringLiteral("Липсват файловете на модела")));

    // Повреден модел: програмата не бива да спре, а да обясни.
    for (const QString &name : {QStringLiteral("model.onnx"), QStringLiteral("letters.txt")}) {
        QFile file(folder.filePath(name));
        QVERIFY(file.open(QIODevice::WriteOnly) && file.write("това не е модел") > 0);
    }
    error.clear();
    QVERIFY(!NeuralReader::load(folder.path(), &error));
    QVERIFY(error.contains(QStringLiteral("ONNX Runtime")));
}

namespace {

// Страница с по един текст на ред и местата на думите, както би ги намерил Tesseract.
QImage pageWith(const QStringList &lines, QList<OcrWord> *words)
{
    QImage page(1400, 80 * int(lines.size()) + 80, QImage::Format_RGB32);
    page.fill(Qt::white);
    QPainter painter(&page);
    QFont font(QStringLiteral("Times New Roman"));
    font.setPixelSize(42);
    painter.setFont(font);
    const QFontMetrics metrics(font);
    for (int line = 0; line < lines.size(); ++line) {
        int x = 60;
        const int base = 100 + 80 * line;
        for (const QString &text : lines[line].split(' ')) {
            painter.drawText(x, base, text);
            OcrWord word;
            word.text = QStringLiteral("?"); // мрежата не гледа нашия прочит
            word.box = metrics.tightBoundingRect(text).translated(x, base);
            word.line = line;
            *words << word;
            x += metrics.horizontalAdvance(text) + metrics.horizontalAdvance(' ');
        }
    }
    return page;
}

} // namespace

void TestNeuralReader::readsRenderedText()
{
    QString error;
    const NeuralReader *reader = NeuralReader::shared(&error);
    if (!reader && error.contains(QStringLiteral("onnxruntime.dll")))
        QSKIP("На този компютър няма ONNX Runtime.");
    QVERIFY2(reader, qPrintable(error));

    const QStringList lines{QStringLiteral("Сърцето бие около 70 пъти в минута."),
                            QStringLiteral("През 1896 г. д-р Müller описва USB и pH 7,5.")};
    QList<OcrWord> words;
    const QImage page = pageWith(lines, &words);
    const auto read = reader->read(page, words, &error);
    QVERIFY2(read, qPrintable(error));
    QStringList texts{QString(), QString()};
    for (const OcrWord &word : *read) {
        texts[word.line] += (texts[word.line].isEmpty() ? "" : " ") + word.text;
        QVERIFY(word.confidence > 0 && word.confidence <= 100);
        QVERIFY(page.rect().contains(word.box));
    }
    QCOMPARE(texts, lines);
}

// Подминатите места са вмъкнати в текста с нови номера на редове и са без
// текст. Мрежата ги чете там, където са, а не накрая.
void TestNeuralReader::readsInTheOrderOfThePage()
{
    QString error;
    const NeuralReader *reader = NeuralReader::shared(&error);
    if (!reader)
        QSKIP("На този компютър няма ONNX Runtime.");
    QList<OcrWord> words;
    const QImage page = pageWith({QStringLiteral("Първи"), QStringLiteral("втори"), QStringLiteral("трети")}, &words);
    words[1].line = 7;
    words[1].text.clear();
    const auto read = reader->read(page, words, &error);
    QVERIFY2(read, qPrintable(error));
    QCOMPARE(read->size(), 3);
    QCOMPARE(read->at(1).text, QStringLiteral("втори"));
    QCOMPARE(read->at(1).line, 7);
    QCOMPARE(read->at(2).text, QStringLiteral("трети"));
}

void TestNeuralReader::refusesLettersFromAnotherModel()
{
    QTemporaryDir folder;
    QString error;
    const auto reader = NeuralReader::load(copyOfModel(folder, "а\r\nб\r\nв\r\n"), &error);
    if (!reader && error.contains(QStringLiteral("onnxruntime.dll")))
        QSKIP("На този компютър няма ONNX Runtime.");
    QVERIFY2(reader, qPrintable(error));
    QList<OcrWord> words;
    const QImage page = pageWith({QStringLiteral("дума")}, &words);
    QVERIFY(!reader->read(page, words, &error));
    QVERIFY(error.contains(QStringLiteral("не са от една и съща версия")));
}

void TestNeuralReader::stopsWhenThePageIsRemoved()
{
    QString error;
    const NeuralReader *reader = NeuralReader::shared(&error);
    if (!reader)
        QSKIP("На този компютър няма ONNX Runtime.");
    QList<OcrWord> words;
    const QImage page = pageWith({QStringLiteral("дума")}, &words);
    const std::atomic_bool stop = true;
    QVERIFY(!reader->read(page, words, &error, &stop));
}

QTEST_MAIN(TestNeuralReader)
#include "tst_neuralreader.moc"
