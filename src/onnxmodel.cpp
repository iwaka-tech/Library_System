#include "onnxmodel.h"

#include <QCoreApplication>
#include <QLibrary>
#include <QStringList>

#include <utility>

// Обектите на ONNX Runtime. Какво има вътре, знае само тя - ние пазим указател
// и ѝ го подаваме обратно.
struct OrtStatus;
struct OrtEnv;
struct OrtSession;
struct OrtSessionOptions;
struct OrtRunOptions;
struct OrtMemoryInfo;
struct OrtValue;
struct OrtTensorTypeAndShapeInfo;
struct OrtAllocator;

namespace {

constexpr int kOnlyErrors = 3;     // ORT_LOGGING_LEVEL_ERROR
constexpr int kFloat = 1;          // ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT
constexpr int kDeviceMemory = 0;   // OrtDeviceAllocator
constexpr int kDefaultMemory = 0;  // OrtMemTypeDefault

// Функциите на библиотеката. Тя не ги изнася по имена, а дава таблица с
// адресите им. Номерата са от нейния onnxruntime_c_api.h. Нови функции се
// добавят само в края на таблицата, затова номерата важат за всяка версия, а
// всички функции тук ги има още от първата.
//
// Всяка функция с резултат OrtStatus* връща nullptr при успех.
class Runtime
{
    void *const *m_table;

    // Един адрес от таблицата, който се превръща във функция от нужния тип.
    struct Entry
    {
        void *address;
        template<typename Function> operator Function() const { return reinterpret_cast<Function>(address); }
    };
    Entry at(int number) const { return {m_table[number]}; }

public:
    explicit Runtime(void *const *table) : m_table(table) {}

    const char *(*errorText)(const OrtStatus *) = at(2);
    OrtStatus *(*createEnv)(int logLevel, const char *name, OrtEnv **) = at(3);
    OrtStatus *(*disableTelemetry)(const OrtEnv *) = at(6);
    OrtStatus *(*createSession)(const OrtEnv *, const void *model, size_t size, const OrtSessionOptions *,
                                OrtSession **) = at(8);
    OrtStatus *(*run)(OrtSession *, const OrtRunOptions *, const char *const *inputNames, const OrtValue *const *inputs,
                      size_t inputCount, const char *const *outputNames, size_t outputCount, OrtValue **outputs) = at(9);
    OrtStatus *(*createOptions)(OrtSessionOptions **) = at(10);
    OrtStatus *(*disableMemoryPattern)(OrtSessionOptions *) = at(17);
    OrtStatus *(*setThreads)(OrtSessionOptions *, int count) = at(24);
    OrtStatus *(*inputName)(const OrtSession *, size_t index, OrtAllocator *, char **) = at(36);
    OrtStatus *(*outputName)(const OrtSession *, size_t index, OrtAllocator *, char **) = at(37);
    OrtStatus *(*createTensor)(const OrtMemoryInfo *, void *data, size_t bytes, const qint64 *shape, size_t dimensions,
                               int type, OrtValue **) = at(49);
    OrtStatus *(*tensorData)(OrtValue *, void **) = at(51);
    OrtStatus *(*dimensionCount)(const OrtTensorTypeAndShapeInfo *, size_t *) = at(61);
    OrtStatus *(*dimensions)(const OrtTensorTypeAndShapeInfo *, qint64 *, size_t count) = at(62);
    OrtStatus *(*tensorShape)(const OrtValue *, OrtTensorTypeAndShapeInfo **) = at(65);
    OrtStatus *(*createMemoryInfo)(int allocator, int memory, OrtMemoryInfo **) = at(69);
    OrtStatus *(*freeText)(OrtAllocator *, void *) = at(76);
    OrtStatus *(*defaultAllocator)(OrtAllocator **) = at(78);
    void (*releaseEnv)(OrtEnv *) = at(92);
    void (*releaseStatus)(OrtStatus *) = at(93);
    void (*releaseMemoryInfo)(OrtMemoryInfo *) = at(94);
    void (*releaseSession)(OrtSession *) = at(95);
    void (*releaseValue)(OrtValue *) = at(96);
    void (*releaseShape)(OrtTensorTypeAndShapeInfo *) = at(99);
    void (*releaseOptions)(OrtSessionOptions *) = at(100);
};

// Указател, който сам освобождава обекта - с функцията на библиотеката.
template<typename T> using Owned = std::unique_ptr<T, void (*)(T *)>;

// Успешно ли е извикването? Ако не - записва обяснението.
bool succeeded(const Runtime &ort, OrtStatus *status, QString *errorMessage)
{
    if (!status)
        return true;
    if (errorMessage)
        *errorMessage = QStringLiteral("ONNX Runtime: %1").arg(QString::fromUtf8(ort.errorText(status)));
    ort.releaseStatus(status);
    return false;
}

// Библиотеката се зарежда веднъж за цялата програма. nullptr - ако я няма.
const Runtime *loadedRuntime()
{
    static const std::unique_ptr<Runtime> runtime = [] {
        // Първо до самата програма (ако е разпространена с нея), после в
        // Windows. Пътят винаги е пълен: само по име Windows може да зареди
        // чужда библиотека, която се казва по същия начин.
        QStringList places{QCoreApplication::applicationDirPath() + QStringLiteral("/onnxruntime")};
#ifdef Q_OS_WIN
        places << qEnvironmentVariable("SystemRoot", QStringLiteral("C:/Windows")) + QStringLiteral("/System32/onnxruntime");
#else
        places << QStringLiteral("onnxruntime"); // libonnxruntime.so от папките на системата
#endif
        for (const QString &place : std::as_const(places)) {
            // Единствената функция с име. Тя връща таблица, чийто първи адрес
            // е GetApi(версия), а GetApi връща голямата таблица с функции.
            using BaseFunction = void *const *(*)();
            using ApiFunction = void *const *(*)(quint32 version);
            const auto base = reinterpret_cast<BaseFunction>(QLibrary(place).resolve("OrtGetApiBase"));
            void *const *table = base ? reinterpret_cast<ApiFunction>(base()[0])(1) : nullptr;
            if (table)
                return std::make_unique<Runtime>(table);
        }
        return std::unique_ptr<Runtime>();
    }();
    return runtime.get();
}

} // namespace

struct OnnxModel::Data
{
    const Runtime &ort;
    // Освобождават се в обратен ред: мрежата преди средата, в която живее.
    Owned<OrtEnv> env;
    Owned<OrtMemoryInfo> memory;
    Owned<OrtSession> session;
    QByteArray inputName;
    QByteArray outputName;
};

OnnxModel::OnnxModel(std::unique_ptr<Data> data)
    : d(std::move(data))
{
}

OnnxModel::~OnnxModel() = default;

std::unique_ptr<OnnxModel> OnnxModel::load(const QByteArray &model, int threads, QString *errorMessage)
{
    const Runtime *ort = loadedRuntime();
    if (!ort) {
        if (errorMessage)
            *errorMessage = QStringLiteral("Липсва библиотеката ONNX Runtime (onnxruntime.dll).");
        return nullptr;
    }
    const auto ok = [&](OrtStatus *status) { return succeeded(*ort, status, errorMessage); };

    OrtEnv *env = nullptr;
    OrtMemoryInfo *memory = nullptr;
    OrtSessionOptions *rawOptions = nullptr;
    if (!ok(ort->createEnv(kOnlyErrors, "LibrarySystem", &env)))
        return nullptr;
    std::unique_ptr<Data> data(new Data{*ort, {env, ort->releaseEnv}, {nullptr, ort->releaseMemoryInfo},
                                        {nullptr, ort->releaseSession}, {}, {}});
    // Да не праща на Microsoft данни за работата си.
    if (!ok(ort->disableTelemetry(env)) || !ok(ort->createMemoryInfo(kDeviceMemory, kDefaultMemory, &memory)))
        return nullptr;
    data->memory.reset(memory);

    if (!ok(ort->createOptions(&rawOptions)))
        return nullptr;
    const Owned<OrtSessionOptions> options(rawOptions, ort->releaseOptions);
    // Планът за паметта се пази за всяка големина на входа. При нас почти
    // всяко парче е с различна ширина и плановете само биха се трупали.
    OrtSession *session = nullptr;
    if (!ok(ort->setThreads(rawOptions, threads)) || !ok(ort->disableMemoryPattern(rawOptions))
        || !ok(ort->createSession(env, model.constData(), size_t(model.size()), rawOptions, &session)))
        return nullptr;
    data->session.reset(session);

    // Имената на входа и изхода са записани в самия модел.
    OrtAllocator *allocator = nullptr;
    char *input = nullptr, *output = nullptr;
    if (!ok(ort->defaultAllocator(&allocator)) || !ok(ort->inputName(session, 0, allocator, &input))
        || !ok(ort->outputName(session, 0, allocator, &output)))
        return nullptr;
    data->inputName = input;
    data->outputName = output;
    ok(ort->freeText(allocator, input));
    ok(ort->freeText(allocator, output));
    return std::unique_ptr<OnnxModel>(new OnnxModel(std::move(data)));
}

std::optional<Tensor> OnnxModel::run(Tensor input, QString *errorMessage) const
{
    const Runtime &ort = d->ort;
    const auto ok = [&](OrtStatus *status) { return succeeded(ort, status, errorMessage); };

    // Данните не се копират: библиотеката чете направо от input.values.
    OrtValue *value = nullptr;
    if (!ok(ort.createTensor(d->memory.get(), input.values.data(), input.values.size() * sizeof(float), input.shape.data(),
                             input.shape.size(), kFloat, &value)))
        return std::nullopt;
    const Owned<OrtValue> in(value, ort.releaseValue);

    const char *inputName = d->inputName.constData(), *outputName = d->outputName.constData();
    const OrtValue *inputs[] = {in.get()};
    value = nullptr;
    if (!ok(ort.run(d->session.get(), nullptr, &inputName, inputs, 1, &outputName, 1, &value)))
        return std::nullopt;
    const Owned<OrtValue> out(value, ort.releaseValue);

    OrtTensorTypeAndShapeInfo *rawShape = nullptr;
    if (!ok(ort.tensorShape(out.get(), &rawShape)))
        return std::nullopt;
    const Owned<OrtTensorTypeAndShapeInfo> shape(rawShape, ort.releaseShape);
    size_t dimensions = 0;
    void *numbers = nullptr;
    if (!ok(ort.dimensionCount(shape.get(), &dimensions)))
        return std::nullopt;
    Tensor result;
    result.shape.resize(dimensions);
    if (!ok(ort.dimensions(shape.get(), result.shape.data(), dimensions)) || !ok(ort.tensorData(out.get(), &numbers)))
        return std::nullopt;
    qint64 count = 1;
    for (qint64 size : result.shape)
        count *= size;
    const float *first = static_cast<const float *>(numbers);
    result.values.assign(first, first + count);
    return result;
}
