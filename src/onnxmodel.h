#pragma once

// Изпълнява готова невронна мрежа от .onnx файл.
//
// ONNX е общ формат за невронни мрежи: мрежата се обучава с една програма
// (нашата - с PaddlePaddle), а се изпълнява с друга. Изпълнява я ONNX Runtime -
// библиотека на Microsoft с отворен код, която идва и с Windows
// (System32\onnxruntime.dll).
//
// Библиотеката не се свързва при компилирането, а се зарежда, докато
// програмата работи. Ако я няма, програмата пак тръгва и всичко друго работи -
// липсва само проверката с ИИ. По същия начин Qt зарежда драйвера за SQLite.

#include <QByteArray>
#include <QString>

#include <memory>
#include <optional>
#include <vector>

// Таблица с числа с няколко измерения - това влиза в мрежата и излиза от нея.
struct Tensor
{
    std::vector<qint64> shape; // {1, 3, 48, 320} = 1 снимка, 3 цвята, 48 реда, 320 колони
    std::vector<float> values;
};

class OnnxModel
{
public:
    // threads - колко нишки да работят по една сметка. nullptr = не става, а
    // errorMessage казва защо (няма библиотека или файлът е повреден).
    static std::unique_ptr<OnnxModel> load(const QByteArray &model, int threads, QString *errorMessage);
    ~OnnxModel();

    // Прекарва входа през мрежата. Може да се вика от няколко нишки едновременно.
    std::optional<Tensor> run(Tensor input, QString *errorMessage = nullptr) const;

private:
    struct Data; // типовете на библиотеката остават скрити в .cpp файла
    explicit OnnxModel(std::unique_ptr<Data> data);
    std::unique_ptr<Data> d;
};
