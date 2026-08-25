#include "RemoteOcrProvider.h"

#include <QCoreApplication>
#include <QHostAddress>
#include <QTcpServer>
#include <QTcpSocket>

#include <cassert>

namespace {
OcrResponse requestAgainst(int status, const QByteArray &body)
{
    QTcpServer server;
    assert(server.listen(QHostAddress::LocalHost, 0));
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&]() {
        QTcpSocket *socket = server.nextPendingConnection();
        QObject::connect(socket, &QTcpSocket::readyRead, socket, [=]() {
            socket->readAll();
            const QByteArray reason = status == 200 ? "OK" : "Internal Server Error";
            const QByteArray response =
                "HTTP/1.1 " + QByteArray::number(status) + " " + reason
                + "\r\nContent-Type: application/json\r\nContent-Length: "
                + QByteArray::number(body.size())
                + "\r\nConnection: close\r\n\r\n" + body;
            socket->write(response);
            socket->disconnectFromHost();
        });
    });

    OcrConfiguration configuration;
    configuration.serviceUrl =
        QUrl(QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort()));
    configuration.timeoutMs = 1000;
    RemoteOcrProvider provider(configuration);
    return provider.recognize(QImage(8, 8, QImage::Format_RGB32));
}
}

int main(int argc, char *argv[])
{
    QCoreApplication application(argc, argv);

    const OcrResponse success = requestAgainst(
        200,
        R"({"text":"货位 A-01","elapsedMs":12,"requestId":"test"})");
    assert(success.isSuccessful());
    assert(success.text == QStringLiteral("货位 A-01"));
    assert(success.provider == QStringLiteral("remote"));

    const OcrResponse serverError =
        requestAgainst(500, R"({"code":"failed","message":"推理失败"})");
    assert(!serverError.isSuccessful());
    assert(serverError.error == QStringLiteral("推理失败"));

    const OcrResponse invalidJson = requestAgainst(200, "not-json");
    assert(!invalidJson.isSuccessful());
    return 0;
}
