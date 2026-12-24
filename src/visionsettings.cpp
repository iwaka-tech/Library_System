#include "visionsettings.h"

#include <QDir>
#include <QSettings>
#include <QStandardPaths>
#include <QTimeZone>

#include <algorithm>
#include <utility>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX // иначе windows.h прави макроси min и max, които чупят std::min и std::max
#endif
#include <windows.h>
#include <dpapi.h>
#endif

namespace {

const QString kEnabled = QStringLiteral("vision/enabled");
const QString kKey = QStringLiteral("vision/key");
const QString kEndpoint = QStringLiteral("vision/endpoint");
const QString kLimit = QStringLiteral("vision/monthly_limit");
const QString kMonth = QStringLiteral("vision/month");
const QString kUsed = QStringLiteral("vision/used");

#ifdef Q_OS_WIN
// protect = true шифрова, false - отключва. Празен резултат = не е станало.
QByteArray dpapi(const QByteArray &data, bool protect)
{
    DATA_BLOB in{DWORD(data.size()), reinterpret_cast<BYTE *>(const_cast<char *>(data.constData()))};
    DATA_BLOB out{0, nullptr};
    // UI_FORBIDDEN: Windows да не показва свои прозорци, а да върне грешка.
    const BOOL ok = protect ? CryptProtectData(&in, L"LibrarySystem", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)
                            : CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out);
    if (!ok)
        return {};
    const QByteArray result(reinterpret_cast<const char *>(out.pbData), qsizetype(out.cbData));
    SecureZeroMemory(out.pbData, out.cbData);
    LocalFree(out.pbData); // паметта я е заделил Windows - връщаме му я
    return result;
}
#else
QByteArray dpapi(const QByteArray &, bool)
{
    return {}; // само под Windows; другаде ключът не се записва
}
#endif

} // namespace

// --- VisionSettings ----------------------------------------------------------

bool VisionSettings::isOffered(const QString &path)
{
    return QSettings(path, QSettings::IniFormat).value(QStringLiteral("features/google_check"), false).toBool();
}

QString VisionSettings::defaultFilePath()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath(QStringLiteral("settings.ini"));
}

QUrl VisionSettings::defaultEndpoint()
{
    return QUrl(QStringLiteral("https://vision.googleapis.com/v1/images:annotate"));
}

bool VisionSettings::isSafeEndpoint(const QUrl &url)
{
    if (!url.isValid() || url.host().isEmpty())
        return false;
    const bool thisComputer = url.host() == QLatin1String("127.0.0.1") || url.host() == QLatin1String("localhost");
    return url.scheme() == QLatin1String("https") || (thisComputer && url.scheme() == QLatin1String("http"));
}

VisionSettings VisionSettings::load(const QString &path)
{
    const QSettings ini(path, QSettings::IniFormat);
    VisionSettings settings;
    settings.enabled = ini.value(kEnabled, false).toBool();
    // От друг компютър или потребител ключът не се отключва и остава празен.
    settings.apiKey = QString::fromUtf8(dpapi(QByteArray::fromBase64(ini.value(kKey).toByteArray()), false));
    const QUrl endpoint(ini.value(kEndpoint).toString());
    if (isSafeEndpoint(endpoint))
        settings.endpoint = endpoint;
    settings.monthlyLimit = std::max(0, ini.value(kLimit, kFreePages).toInt());
    return settings;
}

bool VisionSettings::save(QString *errorMessage, const QString &path) const
{
    const auto fail = [errorMessage](const QString &text) {
        if (errorMessage)
            *errorMessage = text;
        return false;
    };
    QByteArray locked;
    if (!apiKey.isEmpty()) {
        locked = dpapi(apiKey.toUtf8(), true).toBase64();
        if (locked.isEmpty())
            return fail(QStringLiteral("Windows не успя да шифрова ключа, затова той не е записан."));
    }
    QSettings ini(path, QSettings::IniFormat);
    ini.setValue(kEnabled, enabled);
    ini.setValue(kLimit, monthlyLimit);
    if (locked.isEmpty())
        ini.remove(kKey);
    else
        ini.setValue(kKey, locked);
    if (endpoint == defaultEndpoint())
        ini.remove(kEndpoint); // ако Google смени адреса, стига нова версия на програмата
    else
        ini.setValue(kEndpoint, endpoint.toString());
    ini.sync();
    if (ini.status() != QSettings::NoError)
        return fail(QStringLiteral("Настройките не могат да бъдат записани в %1.").arg(QDir::toNativeSeparators(path)));
    return true;
}

// --- VisionUsage -------------------------------------------------------------

VisionUsage::VisionUsage(QString path)
    : m_path(std::move(path))
{
}

QString VisionUsage::billingMonth(const QDateTime &now)
{
    const QTimeZone pacific("America/Los_Angeles");
    return (pacific.isValid() ? now.toTimeZone(pacific) : now.toOffsetFromUtc(-8 * 3600)).toString(QStringLiteral("yyyy-MM"));
}

int VisionUsage::used(const QDateTime &now) const
{
    const QSettings ini(m_path, QSettings::IniFormat);
    return ini.value(kMonth).toString() == billingMonth(now) ? ini.value(kUsed).toInt() : 0; // нов месец - от нула
}

bool VisionUsage::take(int limit, const QDateTime &now)
{
    const int already = used(now);
    if (already >= limit)
        return false;
    QSettings ini(m_path, QSettings::IniFormat);
    ini.setValue(kMonth, billingMonth(now));
    ini.setValue(kUsed, already + 1);
    return true;
}

void VisionUsage::giveBack(const QDateTime &now)
{
    const int already = used(now);
    if (already > 0)
        QSettings(m_path, QSettings::IniFormat).setValue(kUsed, already - 1);
}
