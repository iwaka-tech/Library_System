#pragma once

// Чете страниците на заден план, докато библиотекарят снима следващите.
//
// Пътят на една страница:
//   снимка -> Tesseract + добра ли е снимката (pagecheck.h)
//          -> втори прочит от изкуствен интелект: невронната мрежа на този
//             компютър (neuralreader.h) или Google Vision, ако е включен
//          -> сравнение дума по дума (ocrcompare.h) -> готова
// Четенето и мрежата работят в отделни нишки. При всяка промяна се праща
// сигнал changed() и прозорецът показва новото.

#include "ocrcompare.h"
#include "pagecheck.h"
#include "visionclient.h"
#include "visionsettings.h"

#include <QHash>
#include <QObject>
#include <QStringList>
#include <QThreadPool>

#include <atomic>
#include <functional>
#include <memory>
#include <optional>

// Една снимана страница и всичко, което знаем за нея.
struct ScannedPage
{
    enum class State {
        Reading,  // чака реда си или се чете от Tesseract
        Checking, // чете я и ИИ
        Ready
    };

    State state = State::Reading;
    QString imagePath;    // снимката; ако е била обърната, файлът вече е изправен
    int rotated = 0;      // с колко градуса е изправена
    QList<OcrWord> words; // нашият прочит, преди сравнението
    CheckedText text;     // прочетеното и спорните места
    QStringList problems; // защо да се снима пак (или защо изобщо не е прочетена)
    bool tooFar = false;  // чете се, но от по-близо би се прочела по-точно
    bool accepted = false; // библиотекарят е казал "Добре е така" въпреки проблемите
    std::optional<SecondReader> checkedBy; // кой ИИ я е проверил; празно = никой
    QString note;         // защо не е проверена

    bool isReady() const { return state == State::Ready; }
    bool isBad() const { return isReady() && !problems.isEmpty() && !accepted; }
};

class PageReader : public QObject
{
    Q_OBJECT

public:
    // Как се чете една страница и как се прави вторият прочит на този
    // компютър (nullopt = не става, а error казва защо). Тестовете ги заменят,
    // за да не чакат Tesseract и мрежата. check може и да липсва.
    using ReadFunction = std::function<PageReading(const QImage &, const std::atomic_bool *stop)>;
    using CheckFunction = std::function<std::optional<QList<OcrWord>>(const QImage &page, const QList<OcrWord> &words,
                                                                      QString *error, const std::atomic_bool *stop)>;
    static std::optional<QList<OcrWord>> readWithNetwork(const QImage &page, const QList<OcrWord> &words, QString *error,
                                                         const std::atomic_bool *stop);

    explicit PageReader(QObject *parent = nullptr, ReadFunction read = PageCheck::read,
                        CheckFunction check = readWithNetwork);
    ~PageReader() override; // спира започнатото четене

    // Включва, изключва или сменя проверката с Google за следващите страници.
    // Докато е включена, замества проверката с мрежата.
    void setVision(const VisionSettings &settings, const VisionUsage &usage = VisionUsage());
    bool usesVision() const { return m_vision != nullptr; }

    int add(const QString &imagePath); // връща номер, с който страницата се търси
    void remove(int id);
    const ScannedPage *page(int id) const;
    int unfinished() const; // колко страници още се четат

    // --- решенията на библиотекаря ---
    void answer(int id, int dispute, Dispute::Answer answer, const QString &typed = {});
    void takeAllFromGoogle(int id); // за всички места без отговор
    // Страницата е добра, въпреки забележките. false - пак са в сила.
    void accept(int id, bool accepted = true);

    // Готовите страници, които ИИ не е успял да провери (напр. няма интернет
    // до Google). checkMissing() ги изпраща пак.
    QList<int> unverified() const;
    void checkMissing();

signals:
    void changed(int id);
    // Google няма да приеме и следващите страници (грешен ключ, стигнат лимит).
    void visionStopped(const QString &why);

private:
    struct Job
    {
        ScannedPage page;
        bool atGoogle = false; // чака отговор от Google, а не от мрежата
        std::shared_ptr<std::atomic_bool> stop = std::make_shared<std::atomic_bool>(false);
    };
    void onRead(int id, const PageReading &reading);
    void startCheck(int id);
    void checkHere(int id);
    void sendToGoogle(int id);
    void onChecked(int id, const QList<OcrWord> &words, SecondReader by);
    void onVisionFailed(int id, const VisionError &error);
    QList<int> closeVision(); // връща страниците, които са чакали отговор
    void finish(int id);

    ReadFunction m_read;
    CheckFunction m_check;
    QThreadPool m_pool;
    QHash<int, Job> m_jobs;
    int m_lastId = 0;
    VisionClient *m_vision = nullptr;
};
