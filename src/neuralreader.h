#pragma once

// Вторият прочит на страницата - с невронна мрежа, която работи на самия
// компютър: без интернет, без ключ и без такси. Снимките не излизат оттук.
//
// Мрежата е PP-OCRv5 за кирилица (проектът PaddleOCR, лиценз Apache 2.0).
// Файловете ѝ са в models/ocr-cyrillic. Обучена е да чете един ред текст:
//  1. Къде са редовете, вече знаем от Tesseract. Всеки ред се реже на парчета
//     от по няколко думи.
//  2. Парчето се смалява до 48 точки височина - такива са били и редовете, с
//     които мрежата е обучавана.
//  3. Мрежата минава по него отляво надясно и на всяка стъпка (8 точки) казва
//     колко е вероятно там да има всяка от 850-те букви и знаци.
//  4. От най-вероятните букви се сглобяват думите (вж. decode).

#include "ocrwords.h"
#include "onnxmodel.h"

#include <QImage>
#include <QList>
#include <QRect>
#include <QString>
#include <QStringList>

#include <atomic>
#include <memory>
#include <optional>

class NeuralReader
{
public:
    // Парче от ред, което мрежата чете наведнъж.
    struct Piece
    {
        QRect words; // мястото на думите
        QRect crop;  // същото с малко поле наоколо - това се изрязва от снимката
    };

    // Зарежда мрежата от папката с файловете ѝ. Трае около 0,3 s. nullptr = не
    // става, а errorMessage казва защо.
    static std::unique_ptr<NeuralReader> load(const QString &folder, QString *errorMessage);
    // Папката models/ocr-cyrillic до самата програма.
    static QString defaultFolder();
    // Общата за програмата мрежа. Зарежда се при първото поискване.
    static const NeuralReader *shared(QString *errorMessage);

    // Прочита страницата. words са думите на Tesseract - от тях са местата на
    // редовете. Трае 2-3 s, затова се вика от отделна нишка (може и от няколко).
    std::optional<QList<OcrWord>> read(const QImage &page, const QList<OcrWord> &words, QString *errorMessage,
                                       const std::atomic_bool *stop = nullptr) const;

    // --- Отделните стъпки (чисти функции, за да се тестват) ---

    // Реже един ред на парчета. Дълъг ред наведнъж се чете по-бавно, а дума по
    // дума - по-неточно: мрежата познава главните букви по съседните думи.
    static QList<Piece> piecesOf(QList<OcrWord> line);
    // Парчето като числа от -1 (черно) до 1 (бяло).
    static Tensor inputOf(const QImage &piece);
    // Изходът на мрежата -> думи.
    static QList<OcrWord> decode(const Tensor &output, const QStringList &letters, const Piece &piece);

private:
    std::unique_ptr<OnnxModel> m_model;
    QStringList m_letters;
};
