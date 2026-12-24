#pragma once

// Случаен ключ, който знае само този, на когото е даден: сесия за вход,
// анонимен въпрос. В базата се пази само отпечатъкът му - който прочете
// базата, не може да се представи с него.

#include <QByteArray>
#include <QCryptographicHash>
#include <QRandomGenerator>
#include <QString>

namespace SecretKey {

// 32 случайни байта от генератора на операционната система (криптографски
// сигурен) -> 43 знака base64url, които могат да стоят в бисквитка.
inline QString create()
{
    QByteArray bytes(32, Qt::Uninitialized);
    QRandomGenerator::system()->fillRange(reinterpret_cast<quint32 *>(bytes.data()), bytes.size() / 4);
    return QString::fromLatin1(bytes.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

// SHA-256, 64 шестнадесетични знака.
inline QString hash(const QString &key)
{
    return QString::fromLatin1(QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha256).toHex());
}

} // namespace SecretKey
