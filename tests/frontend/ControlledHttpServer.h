#pragma once

#include <QHostAddress>
#include <QPointer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>

class ControlledHttpServer : public QObject
{
public:
    ControlledHttpServer()
    {
        connect(&server_, &QTcpServer::newConnection, this, [this]() {
            while (server_.hasPendingConnections()) {
                QTcpSocket *socket = server_.nextPendingConnection();
                connect(socket, &QTcpSocket::readyRead, this, [this, socket]() {
                    if (socket->property("complete").toBool()) {
                        socket->readAll();
                        return;
                    }
                    const QByteArray bytes = socket->property("bytes").toByteArray() + socket->readAll();
                    socket->setProperty("bytes", bytes);
                    const int headerEnd = bytes.indexOf("\r\n\r\n");
                    if (headerEnd < 0) return;
                    int length = 0;
                    for (const QByteArray &header : bytes.left(headerEnd).split('\n')) {
                        if (header.toLower().startsWith("content-length:"))
                            length = header.mid(15).trimmed().toInt();
                    }
                    if (bytes.size() < headerEnd + 4 + length) return;
                    socket->setProperty("complete", true);
                    requests.append({bytes, socket});
                });
            }
        });
    }

    struct Request { QByteArray bytes; QPointer<QTcpSocket> socket; };
    QList<Request> requests;

    bool listen() { return server_.listen(QHostAddress::LocalHost); }
    QUrl baseUrl() const { return QUrl(QStringLiteral("http://127.0.0.1:%1").arg(server_.serverPort())); }
    int count(const QByteArray &prefix) const
    {
        int total = 0;
        for (const Request &request : requests) if (request.bytes.startsWith(prefix)) ++total;
        return total;
    }
    int index(const QByteArray &prefix, const QByteArray &contains = QByteArray()) const
    {
        for (int i = 0; i < requests.size(); ++i)
            if (requests.at(i).bytes.startsWith(prefix) && requests.at(i).bytes.contains(contains)) return i;
        return -1;
    }
    bool reply(int index, const QByteArray &body, const QByteArray &status = "200 OK")
    {
        if (index < 0 || index >= requests.size() || !requests.at(index).socket) return false;
        QTcpSocket *socket = requests.at(index).socket;
        socket->write("HTTP/1.1 " + status + "\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: "
            + QByteArray::number(body.size()) + "\r\n\r\n" + body);
        socket->disconnectFromHost();
        return true;
    }
private:
    QTcpServer server_;
};
