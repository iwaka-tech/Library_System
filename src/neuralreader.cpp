#include "neuralreader.h"

#include "ocr.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QHash>

#include <algorithm>
#include <cmath>

namespace {

constexpr int kInputHeight = 48; // с такава височина е обучена мрежата

// Размерите на парчето спрямо височината на реда. Избрани са с измерване: при
// двойно по-къси парчета грешките са два пъти повече, при по-дълги - същите.
constexpr double kLongestPiece = 14; // най-голямата ширина на парче
constexpr double kWideGap = 3;       // толкова празно място значи друга колона
constexpr double kMarginAbove = 0.18;
constexpr double kMarginBeside = 0.3;

// В българския "ь" се пише само пред "о" (синьо, шофьор). Навсякъде другаде
// мрежата е сбъркала "ъ" - на вид са почти еднакви.
QString withHardSigns(QString text)
{
    for (qsizetype i = 0; i < text.size(); ++i) {
        const bool beforeO = i + 1 < text.size() && text.at(i + 1).toLower() == QChar(u'о');
        if (text.at(i) == QChar(u'ь') && !beforeO)
            text[i] = QChar(u'ъ');
        else if (text.at(i) == QChar(u'Ь') && !beforeO)
            text[i] = QChar(u'Ъ');
    }
    return text;
}

QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

} // namespace

QString NeuralReader::defaultFolder()
{
    return QCoreApplication::applicationDirPath() + QStringLiteral("/models/ocr-cyrillic");
}

std::unique_ptr<NeuralReader> NeuralReader::load(const QString &folder, QString *errorMessage)
{
    const QDir dir(folder);
    const QByteArray network = readFile(dir.filePath(QStringLiteral("model.onnx")));
    const QByteArray letters = readFile(dir.filePath(QStringLiteral("letters.txt")));
    if (network.isEmpty() || letters.isEmpty()) {
        if (errorMessage)
            *errorMessage = QStringLiteral("Липсват файловете на модела в папката „%1“.").arg(QDir::toNativeSeparators(folder));
        return nullptr;
    }
    // Една нишка на страница: така или иначе се четат по няколко страници наведнъж.
    auto model = OnnxModel::load(network, 1, errorMessage);
    if (!model)
        return nullptr;
    auto reader = std::make_unique<NeuralReader>();
    reader->m_model = std::move(model);
    // Git може да запише файла с край на редовете за Windows (\r\n).
    reader->m_letters = QString::fromUtf8(letters).remove(QLatin1Char('\r')).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    return reader;
}

const NeuralReader *NeuralReader::shared(QString *errorMessage)
{
    struct Loaded
    {
        QString error;
        std::unique_ptr<NeuralReader> reader;
    };
    // Статична променлива във функция се създава само веднъж, дори няколко
    // нишки да я поискат едновременно - останалите изчакват.
    static const Loaded loaded = [] {
        Loaded result;
        result.reader = load(defaultFolder(), &result.error);
        return result;
    }();
    if (errorMessage)
        *errorMessage = loaded.error;
    return loaded.reader.get();
}

std::optional<QList<OcrWord>> NeuralReader::read(const QImage &page, const QList<OcrWord> &words, QString *errorMessage,
                                                 const std::atomic_bool *stop) const
{
    const QImage gray = page.convertToFormat(QImage::Format_Grayscale8);
    QHash<int, QList<OcrWord>> lines; // номер на ред -> думите в него
    QList<int> order;                 // номерата така, както се чете страницата
    for (const OcrWord &word : words) {
        if (!lines.contains(word.line))
            order << word.line;
        lines[word.line] << word;
    }

    QList<OcrWord> result;
    for (int line : std::as_const(order)) {
        const QList<Piece> pieces = piecesOf(lines.value(line));
        for (Piece piece : pieces) {
            if (stop && *stop)
                return std::nullopt;
            piece.crop &= gray.rect();
            if (piece.crop.width() < 4 || piece.crop.height() < 4)
                continue;
            const auto output = m_model->run(inputOf(gray.copy(piece.crop)), errorMessage);
            if (!output)
                return std::nullopt;
            // Изходът има по едно число за всяка буква, за "нищо" и за интервал.
            if (output->shape.size() != 3 || output->shape[2] != m_letters.size() + 2) {
                if (errorMessage)
                    *errorMessage = QStringLiteral("Файловете на модела не са от една и съща версия.");
                return std::nullopt;
            }
            const QList<OcrWord> read = decode(*output, m_letters, piece);
            for (OcrWord word : read) {
                word.text = withHardSigns(word.text);
                word.line = line;
                word.sure = Ocr::isKnownWord(word.text);
                result << word;
            }
        }
    }
    return result;
}

QList<NeuralReader::Piece> NeuralReader::piecesOf(QList<OcrWord> line)
{
    QList<Piece> pieces;
    if (line.isEmpty())
        return pieces;
    std::sort(line.begin(), line.end(), [](const OcrWord &a, const OcrWord &b) { return a.box.left() < b.box.left(); });
    // Височината на реда: "на" е ниска дума, "Път" е висока, а рамката на някоя
    // дума може да е сгрешена. Затова не най-голямата, а тази на три четвърти.
    QList<int> heights;
    for (const OcrWord &word : std::as_const(line))
        heights << word.box.height();
    std::sort(heights.begin(), heights.end());
    const int height = heights.at(heights.size() * 3 / 4);

    for (qsizetype i = 0; i < line.size();) {
        QRect box = line.at(i++).box;
        while (i < line.size() && line.at(i).box.left() - box.right() < kWideGap * height
               && line.at(i).box.right() - box.left() < kLongestPiece * height)
            box |= line.at(i++).box;
        if (box.height() < height) // само ниски букви - да не излязат по-едри от останалите
            box.adjust(0, -(height - box.height()) / 2, 0, (height - box.height()) / 2);
        const int above = qRound(kMarginAbove * height), beside = qRound(kMarginBeside * height);
        pieces << Piece{box, box.adjusted(-beside, -above, beside, above)};
    }
    return pieces;
}

Tensor NeuralReader::inputOf(const QImage &piece)
{
    const int width = std::max(16, int(std::ceil(double(piece.width()) * kInputHeight / piece.height())));
    const QImage image = piece.scaled(width, kInputHeight, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                             .convertToFormat(QImage::Format_Grayscale8);
    // Мрежата очаква цветна снимка: три таблици една след друга, по една за
    // всеки цвят. Нашата е сива, затова трите са еднакви.
    Tensor input{{1, 3, kInputHeight, width}, {}};
    input.values.reserve(size_t(3) * kInputHeight * width);
    for (int color = 0; color < 3; ++color) {
        for (int y = 0; y < kInputHeight; ++y) {
            const uchar *row = image.constScanLine(y);
            for (int x = 0; x < width; ++x)
                input.values.push_back(row[x] / 127.5f - 1.0f);
        }
    }
    return input;
}

// Мрежата казва по една буква на стъпка, а стъпките са повече от буквите.
// Затова една буква се повтаря, а между две еднакви букви има "нищо":
//   с с _ ъ р р ц _ е   -> сърце
//   р а н _ н н а       -> ранна
// Повторенията се сливат, после "нищо" се маха (правилото се нарича CTC).
// Номер 0 е "нищо", 1 … 850 са буквите, а последният е интервал.
QList<OcrWord> NeuralReader::decode(const Tensor &output, const QStringList &letters, const Piece &piece)
{
    const int steps = int(output.shape.at(1)), choices = int(output.shape.at(2));
    const int space = choices - 1;
    const double stepWidth = double(piece.crop.width()) / steps; // в точки от снимката
    // И най-широките букви ("ШЩ") са по-близо една до друга. Ако разстоянието е
    // по-голямо, мрежата е прескочила нещо, например петно върху дума.
    const double widest = 1.5 * piece.crop.height();

    QList<OcrWord> words;
    QString text;          // думата, която се сглобява в момента
    double weakest = 1;    // вероятността на най-несигурната ѝ буква
    double letter = 0;     // вероятността на последната буква
    int from = 0, to = 0;  // от коя до коя стъпка е думата
    const auto finishWord = [&] {
        if (!text.isEmpty()) {
            OcrWord word;
            word.text = text;
            word.confidence = 100 * std::min(weakest, letter);
            // Буквата е малко по-широка от стъпката, на която е позната.
            const int left = piece.crop.left() + int(std::max(0.0, (from - 0.5) * stepWidth));
            const int right = piece.crop.left() + int((to + 1.5) * stepWidth);
            word.box = QRect(left, piece.words.top(), std::max(1, right - left), piece.words.height());
            words << word;
        }
        text.clear();
        weakest = 1;
    };

    int previous = 0;
    for (int step = 0; step < steps; ++step) {
        const float *chances = output.values.data() + qsizetype(step) * choices;
        const int best = int(std::max_element(chances, chances + choices) - chances);
        if (best == space) {
            finishWord();
        } else if (best != 0) {
            if (best != previous) { // нова буква
                if ((step - to) * stepWidth > widest)
                    finishWord();
                if (text.isEmpty())
                    from = step;
                else
                    weakest = std::min(weakest, letter);
                text += letters.at(best - 1);
                letter = chances[best];
            } else { // същата буква продължава - важи най-ясното ѝ място
                letter = std::max(letter, double(chances[best]));
            }
            to = step;
        }
        previous = best;
    }
    finishWord();
    return words;
}
