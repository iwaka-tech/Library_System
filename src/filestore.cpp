#include "filestore.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>

namespace {
void setError(QString *errorMessage, const QString &text)
{
    if (errorMessage)
        *errorMessage = text;
}
} // namespace

FileStore::FileStore(QString rootDir)
    : m_root(std::move(rootDir))
{
}

QString FileStore::defaultRoot()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath(QStringLiteral("files"));
}

QString FileStore::sha256Of(const QString &filePath, QString *errorMessage)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        setError(errorMessage, file.errorString());
        return {};
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    // addData(QIODevice*) чете на части - големият файл не се зарежда целият в паметта.
    if (!hash.addData(&file)) {
        setError(errorMessage, QStringLiteral("Грешка при четене на файла."));
        return {};
    }
    return QString::fromLatin1(hash.result().toHex());
}

QString FileStore::pathFor(const QString &sha256, const QString &format) const
{
    // Името идва само от отпечатъка и кода на формата - проверяваме ги,
    // за да не може да се "избяга" от папката с "..\".
    static const QRegularExpression hex(QStringLiteral("^[0-9a-f]{64}$"));
    static const QRegularExpression code(QStringLiteral("^[a-z0-9]{1,5}$"));
    if (!hex.match(sha256).hasMatch() || !code.match(format).hasMatch())
        return {};
    return QDir(m_root).filePath(sha256.left(2) + QLatin1Char('/') + sha256 + QLatin1Char('.') + format);
}

bool FileStore::store(const QString &sourcePath, const QString &sha256, const QString &format,
                      QString *errorMessage) const
{
    const QString target = pathFor(sha256, format);
    if (target.isEmpty()) {
        setError(errorMessage, QStringLiteral("Невалиден отпечатък или формат на файла."));
        return false;
    }
    if (QFileInfo::exists(target))
        return true; // същото съдържание вече е тук
    if (!QDir().mkpath(QFileInfo(target).path())) {
        setError(errorMessage, QStringLiteral("Папката за файлове не може да бъде създадена:\n%1")
                                   .arg(QDir::toNativeSeparators(m_root)));
        return false;
    }
    QFile source(sourcePath);
    if (!source.open(QIODevice::ReadOnly)) {
        setError(errorMessage, source.errorString());
        return false;
    }
    // QSaveFile пише във временен файл и го преименува чак при commit().
    QSaveFile out(target);
    if (!out.open(QIODevice::WriteOnly)) {
        setError(errorMessage, out.errorString());
        return false;
    }
    while (!source.atEnd()) {
        const QByteArray chunk = source.read(1024 * 1024);
        if (chunk.isEmpty() || out.write(chunk) != chunk.size()) {
            out.cancelWriting();
            setError(errorMessage, QStringLiteral("Грешка при копиране на файла."));
            return false;
        }
    }
    if (!out.commit()) {
        setError(errorMessage, out.errorString());
        return false;
    }
    return true;
}

bool FileStore::remove(const QString &sha256, const QString &format) const
{
    const QString path = pathFor(sha256, format);
    return !path.isEmpty() && QFile::remove(path);
}
