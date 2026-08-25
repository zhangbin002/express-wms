#include "WmsClient.h"
#include "wms/codec.hpp"

#include <QCoreApplication>
#include <QEventLoop>
#include <QHostAddress>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>

#include <cassert>
#include <string>
#include <vector>

namespace {
void writeResponse(QTcpSocket *socket, const wms::Frame &request)
{
    wms::Frame response;
    response.flags = wms::FrameResponse;
    response.opcode = request.opcode;
    response.requestId = request.requestId;

    if (request.opcode == wms::OpCode::CreateInbound) {
        wms::ByteReader reader(request.payload);
        wms::Order order;
        assert(reader.readStringU8(order.orderNo));
        assert(reader.readStringU8(order.recipientName));
        assert(reader.readStringU8(order.phone));
        assert(reader.readStringU16(order.address));
        assert(reader.readStringU8(order.shelfPrimary));
        assert(reader.readStringU8(order.shelfSecondary));
        order.id = 1;
        order.status = wms::OrderStatus::Inbound;
        order.rowVersion = 1;
        wms::ByteWriter payload;
        assert(wms::encodeOrder(order, payload));
        response.payload = payload.take();
    } else if (request.opcode == wms::OpCode::ListOrders) {
        wms::Order order;
        order.id = 1;
        order.orderNo = "MOCK-001";
        order.recipientName = "Mock User";
        order.status = wms::OrderStatus::Inbound;
        order.rowVersion = 1;
        wms::ByteWriter payload;
        payload.writeU32(1);
        payload.writeU16(1);
        assert(wms::encodeOrder(order, payload));
        response.payload = payload.take();
    }

    const std::vector<std::uint8_t> encoded = wms::encodeFrame(response);
    socket->write(
        reinterpret_cast<const char *>(&encoded[0]),
        static_cast<qint64>(encoded.size()));
}

void processSocket(QTcpSocket *socket, QByteArray *buffer)
{
    buffer->append(socket->readAll());
    while (!buffer->isEmpty()) {
        const std::vector<std::uint8_t> bytes(
            reinterpret_cast<const std::uint8_t *>(buffer->constData()),
            reinterpret_cast<const std::uint8_t *>(buffer->constData())
                + buffer->size());
        wms::Frame request;
        std::size_t consumed = 0;
        std::string error;
        const wms::DecodeResult result =
            wms::decodeFrame(bytes, request, consumed, error);
        if (result == wms::DecodeResult::NeedMoreData) {
            return;
        }
        assert(result == wms::DecodeResult::Ok);
        buffer->remove(0, static_cast<qsizetype>(consumed));
        writeResponse(socket, request);
    }
}
}

int main(int argc, char **argv)
{
    QCoreApplication application(argc, argv);
    QTcpServer server;
    assert(server.listen(QHostAddress::LocalHost, 0));

    int acceptedConnections = 0;
    QTcpSocket *activeSocket = nullptr;
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&]() {
        activeSocket = server.nextPendingConnection();
        ++acceptedConnections;
        QByteArray *buffer = new QByteArray;
        QObject::connect(activeSocket, &QTcpSocket::readyRead, activeSocket, [=]() {
            processSocket(activeSocket, buffer);
        });
        QObject::connect(activeSocket, &QTcpSocket::destroyed, [buffer]() {
            delete buffer;
        });
    });

    WmsConfiguration configuration;
    configuration.host = QStringLiteral("127.0.0.1");
    configuration.port = server.serverPort();
    configuration.connectTimeoutMs = 1000;
    configuration.requestTimeoutMs = 2000;
    WmsClient client(configuration);

    QEventLoop loop;
    bool crudCompleted = false;
    bool reconnectCompleted = false;
    QObject::connect(
        &client,
        &WmsClient::connectionStateChanged,
        &loop,
        [&](WmsConnectionState state, const QString &) {
            if (state != WmsConnectionState::Connected) {
                return;
            }
            if (acceptedConnections > 1) {
                reconnectCompleted = true;
                loop.quit();
                return;
            }
            WmsOrder order;
            order.orderNo = QStringLiteral("MOCK-001");
            order.recipientName = QStringLiteral("Mock User");
            client.createInbound(order);
        });
    QObject::connect(
        &client,
        &WmsClient::orderReceived,
        &loop,
        [&](const WmsOrder &order, const QString &operation) {
            if (operation == QStringLiteral("inbound")) {
                assert(order.orderNo == QStringLiteral("MOCK-001"));
                client.listOrders();
            }
        });
    QObject::connect(
        &client,
        &WmsClient::ordersReceived,
        &loop,
        [&](const QVector<WmsOrder> &orders, quint32 total) {
            assert(total == 1 && orders.size() == 1);
            crudCompleted = true;
            activeSocket->disconnectFromHost();
        });
    QObject::connect(
        &client,
        &WmsClient::operationFailed,
        &loop,
        [&](const QString &, const QString &) { loop.exit(2); });
    QTimer::singleShot(5000, &loop, [&]() { loop.exit(3); });

    client.connectToServer();
    const int result = loop.exec();
    client.disconnectFromServer();
    assert(result == 0);
    assert(crudCompleted);
    assert(reconnectCompleted);
    assert(acceptedConnections >= 2);
    return 0;
}
