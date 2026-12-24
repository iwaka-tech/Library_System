#pragma once

// Google Cloud Vision - вторият, независим четец на страницата.
//
// Снимката се праща по HTTPS, а обратно идва JSON: всяка прочетена дума,
// мястото ѝ на снимката и колко е сигурен Google в нея. Прочетеното не се
// приема на доверие, а се сравнява с нашето (вж. ocrcompare.h).
//
// API ключът пътува в заглавието x-goog-api-key, а не в адреса: адресите
// остават в журнали и съобщения за грешки, заглавията - не.

#include "ocrwords.h"
#include "visionsettings.h"

#include <QByteArray>
#include <QHash>
#include <QImage>
#include <QList>
#include <QObject>
#include <QString>

#include <optional>

class QNetworkAccessManager;
class QNetworkReply;

// Защо Google не е прочел страницата.
struct VisionError
{
    QString message;       // какво се е случило и какво да се направи
    bool stopAll = false;  // същото ще стане и със следващите (грешен ключ, няма билинг)
    bool temporary = false; // има смисъл да се опита пак (претоварен сървър)
};

Q_DECLARE_METATYPE(VisionError) // за да се предава в сигнали и QSignalSpy

// Чисти функции без мрежа - за да се тестват поотделно.
namespace Vision {

// Копието на страницата, което се изпраща.
struct Upload
{
    QByteArray jpeg;
    double scale = 1; // копието е scale пъти по-голямо (под 1 - по-малко) от снимката
};
Upload prepare(const QImage &page);

QByteArray requestBody(const QByteArray &jpeg);

// Думите от отговора, с места в пикселите на снимката. При грешка: nullopt.
std::optional<QList<OcrWord>> readReply(int httpStatus, const QByteArray &body, double scale, VisionError *error);

} // namespace Vision

// Изпраща страници и съобщава прочетеното. Не спира прозореца: отговорите
// идват със сигнали, по няколко страници може да пътуват едновременно.
class VisionClient : public QObject
{
    Q_OBJECT

public:
    explicit VisionClient(VisionSettings settings, VisionUsage usage = VisionUsage(), QObject *parent = nullptr);

    void setRetryDelayMs(int ms) { m_retryDelayMs = ms; }

    // pageId се връща в сигналите. За всяка страница идва точно един сигнал.
    void read(int pageId, const Vision::Upload &page);

signals:
    void finished(int pageId, const QList<OcrWord> &words);
    void failed(int pageId, const VisionError &error);

private:
    void send(int pageId, const QByteArray &body, double scale, int attempt);
    void onReply(QNetworkReply *reply, int pageId, const QByteArray &body, double scale, int attempt);

    VisionSettings m_settings;
    VisionUsage m_usage;
    QNetworkAccessManager *m_network = nullptr;
    int m_retryDelayMs = 2000;
};
