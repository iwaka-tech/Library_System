#pragma once

// Настройките на проверката с Google Cloud Vision (вторият четец при
// сканиране) и броячът на изпратените страници. Пазят се в settings.ini.
//
// API ключът е като парола: който го има, харчи от сметката на библиотеката.
// Затова не се записва в прав текст, а шифрован с DPAPI - защитата, вградена
// в Windows. Тайната за отключване е в профила на потребителя: копиран на друг
// компютър, файлът е безполезен. (DPAPI не пази от програма, която самият
// потребител е пуснал - тя може всичко, което може и той.)

#include <QDateTime>
#include <QString>
#include <QUrl>

struct VisionSettings
{
    // Толкова страници на месец Google чете безплатно.
    static constexpr int kFreePages = 1000;

    bool enabled = false; // изключено, докато библиотекарят не го включи
    QString apiKey;
    QUrl endpoint = defaultEndpoint();
    int monthlyLimit = kFreePages;

    bool isReady() const { return enabled && !apiKey.isEmpty(); }

    static QString defaultFilePath(); // %APPDATA%/LibrarySystem/settings.ini
    // Показва ли се изобщо проверката с Google в програмата? Скрита е, защото
    // Google иска банкова карта, а мрежата на компютъра (neuralreader.h) върши
    // същото без нея. Показва се с ред google_check=true в раздел [features].
    static bool isOffered(const QString &path = defaultFilePath());
    static QUrl defaultEndpoint();
    // Ключът пътува с всяка заявка - затова адресът трябва да е https.
    // Без https може само към същия компютър (така работят тестовете).
    static bool isSafeEndpoint(const QUrl &url);

    static VisionSettings load(const QString &path = defaultFilePath());
    bool save(QString *errorMessage, const QString &path = defaultFilePath()) const;
};

// Колко страници са изпратени този месец.
class VisionUsage
{
public:
    explicit VisionUsage(QString path = VisionSettings::defaultFilePath());

    int used(const QDateTime &now = QDateTime::currentDateTimeUtc()) const;
    // Брои една страница ПРЕДИ да бъде изпратена. false = лимитът е достигнат.
    bool take(int limit, const QDateTime &now = QDateTime::currentDateTimeUtc());
    // Google не е прочел страницата (няма интернет, грешен ключ) - не я броим.
    void giveBack(const QDateTime &now = QDateTime::currentDateTimeUtc());

    // Месецът "2026-12" така, както го смята Google: по тихоокеанско време.
    // В България новият месец започва 10 часа по-рано.
    static QString billingMonth(const QDateTime &now);

private:
    QString m_path;
};
