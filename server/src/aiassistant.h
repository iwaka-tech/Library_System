#pragma once

// Обяснения от ИИ с акаунта на студента в OpenRouter.
//
// OpenRouter е посредник към стотици модели. Студентът влиза там с Google
// (OAuth с PKCE), а ние получаваме ключ, с който питаме от негово име.
// Ползваме само безплатните модели: OpenRouter сам избира кой да отговори,
// а на ден има ограничен брой въпроси - вж. quota().
//
// Библиотеката не плаща нищо. По желание може да сложи и свой безплатен ключ
// (server-keys.ini) - той пише само резюметата на книгите.
//
// Ключът на студента НЕ се пази в базата. Стои в HttpOnly бисквитка в браузъра на
// студента: JavaScript не може да го прочете (защита при XSS), а ако
// някой открадне базата, ключове в нея няма. Сървърът го вижда само
// докато препраща заявката.

#include "httpfetcher.h"

#include <QByteArray>
#include <QHash>
#include <QJsonArray>
#include <QString>

#include <functional>
#include <memory>
#include <mutex>
#include <optional>

// Свързаният акаунт - това, което стои в бисквитката.
struct AiAccount
{
    QString email; // на кого е: бисквитка на друг студент се пренебрегва
    QString key;
};

// Безплатните въпроси за днес (броячът е на OpenRouter, не наш).
struct AiQuota
{
    int limit = 0;
    int remaining = 0;
};

struct AiQuestion
{
    QString task;     // explain | simpler | example | summary | question
    QString question; // при task == question
    QString passage;  // маркираният откъс (може да е празен - цялата страница)
    QString pageText;
    QString page;
    QString bookTitle;
    QString bookAuthor;
    QJsonArray turns; // продължение на разговора: [{role, text}, ...]
};

struct AiError
{
    int status = 502;
    QString message; // празно = няма грешка
    QString code;    // "ai_key" = трябва нов вход; "ai_quota" = въпросите за днес свършиха
};

// Отговор, който още се пише. next() дава поредното парче текст.
class AiAnswer
{
public:
    enum class Next { Text, Waiting, Done, Failed };
    // До waitMs чака. Failed: в text е обяснението за студента.
    Next next(QString *text, int waitMs);
    // Кой модел е избрал OpenRouter (напр. "upstage/solar-pro-3:free").
    QString model() const { return m_model; }
    ~AiAnswer(); // прекъсва заявката, ако студентът се е отказал

private:
    friend class AiAssistant;
    QString consume(const QByteArray &line); // един ред от потока -> текст

    const HttpFetcher *m_fetcher = nullptr;
    std::shared_ptr<HttpStream> m_stream;
    std::function<void()> m_release; // освобождава мястото (вж. Places)
    QString m_model;
    QByteArray m_pending; // непълен ред
    bool m_gotText = false;
    bool m_sawFinish = false;
    bool m_ended = false;
    QString m_failure;
};

class AiAssistant
{
public:
    // urlOverride - за тестовете: фалшив OpenRouter на този адрес.
    AiAssistant(const HttpFetcher &fetcher, const QString &urlOverride);

    // Страницата за вход, към която уеб приложението праща студента.
    QString loginUrl() const { return m_loginUrl; }

    // Бисквитката <-> акаунт.
    static QByteArray toCookie(const AiAccount &account);
    static std::optional<AiAccount> fromCookie(const QString &value, const QString &email);

    // Последната стъпка от входа: еднократен код -> ключ.
    std::optional<QString> exchangeCode(const QString &code, const QString &verifier, AiError *error) const;

    // Колко въпроса остават днес. nullopt = грешка (*error е попълнена) или
    // OpenRouter не казва - тогава просто не показваме число.
    std::optional<AiQuota> quota(const QString &key, AiError *error) const;

    // Проверява въпроса и сглобява разговора (с указанията към модела отпред).
    // nullopt = невалиден въпрос.
    static std::optional<QJsonArray> buildMessages(const AiQuestion &q, QString *error);

    // Изпраща разговора. Връща се, щом моделът започне да отговаря.
    std::shared_ptr<AiAnswer> ask(const AiAccount &account, const QJsonArray &messages, AiError *error) const;
    // Същото, но чака целия отговор. *model - кой модел го е написал.
    std::optional<QString> answer(const AiAccount &account, const QJsonArray &messages, QString *model,
                                  AiError *error) const;

private:
    // Един отговор държи една нишка на сървъра за секунди. Без ограничение
    // няколко студенти биха заели всички.
    static constexpr int MaxAnswers = 12;
    static constexpr int MaxPerStudent = 2;
    struct Places
    {
        std::mutex mutex;
        int total = 0;
        QHash<QString, int> perStudent;
    };

    const HttpFetcher &m_fetcher;
    QString m_apiUrl;
    QString m_loginUrl;
    std::shared_ptr<Places> m_places = std::make_shared<Places>();
};
