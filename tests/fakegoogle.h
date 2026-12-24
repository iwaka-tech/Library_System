#pragma once

// Фалшив Google Vision за тестовете: малък уеб сървър на същия компютър и
// функции, които правят отговори в истинския формат.

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>

namespace {

// Отговаря на всяка заявка със следващия зададен отговор и помни заявките.
class FakeGoogle : public QTcpServer
{
public:
    struct Reply
    {
        int status = 200;
        QByteArray body;
    };
    QList<Reply> replies;
    QList<QByteArray> requests;

    FakeGoogle()
    {
        listen(QHostAddress::LocalHost);
        connect(this, &QTcpServer::newConnection, this, [this] {
            QTcpSocket *socket = nextPendingConnection();
            connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
                QByteArray data = socket->property("data").toByteArray() + socket->readAll();
                socket->setProperty("data", data);
                const qsizetype bodyStart = data.indexOf("\r\n\r\n") + 4;
                const QByteArray lower = data.left(bodyStart).toLower();
                const qsizetype at = lower.indexOf("content-length:");
                const qsizetype length = lower.mid(at + 15, lower.indexOf("\r\n", at) - at - 15).trimmed().toLongLong();
                if (bodyStart < 4 || data.size() < bodyStart + length)
                    return; // още не е дошла цялата
                requests << data;
                const Reply reply = replies.isEmpty() ? Reply{500, "{}"} : replies.takeFirst();
                socket->write("HTTP/1.1 " + QByteArray::number(reply.status) + " X\r\nContent-Type: application/json\r\nContent-Length: "
                              + QByteArray::number(reply.body.size()) + "\r\nConnection: close\r\n\r\n" + reply.body);
                socket->disconnectFromHost();
            });
        });
    }
    QUrl url() const { return QUrl(QStringLiteral("http://127.0.0.1:%1/v1/images:annotate").arg(serverPort())); }
};

// Дума във формата на Google: знаци, място и какво следва след нея.
QJsonObject word(const QString &text, int x, const QString &breakType, double confidence = 0.98)
{
    QJsonArray symbols;
    for (QChar c : text)
        symbols << QJsonObject{{"text", QString(c)}};
    if (!breakType.isEmpty()) {
        QJsonObject last = symbols.last().toObject();
        last["property"] = QJsonObject{{"detectedBreak", QJsonObject{{"type", breakType}}}};
        symbols[symbols.size() - 1] = last;
    }
    const auto corner = [](int x, int y) {
        QJsonObject o{{"y", y}};
        if (x != 0) // нулата липсва - точно както в истинския отговор
            o["x"] = x;
        return o;
    };
    const int right = x + 10 * int(text.size());
    return {{"confidence", confidence},
            {"symbols", symbols},
            {"boundingBox", QJsonObject{{"vertices", QJsonArray{corner(x, 20), corner(right, 20), corner(right, 40), corner(x, 40)}}}}};
}

QByteArray replyWith(const QJsonArray &words)
{
    const QJsonObject paragraph{{"words", words}};
    const QJsonObject block{{"paragraphs", QJsonArray{paragraph}}};
    const QJsonObject page{{"blocks", QJsonArray{block}}};
    const QJsonObject annotation{{"pages", QJsonArray{page}}};
    return QJsonDocument(QJsonObject{{"responses", QJsonArray{QJsonObject{{"fullTextAnnotation", annotation}}}}}).toJson();
}

} // namespace
