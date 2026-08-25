#include "WmsClient.h"

#include "wms/codec.hpp"

#include <QDateTime>
#include <QHash>
#include <QMetaObject>
#include <QTcpSocket>
#include <QTimer>

#include <algorithm>
#include <string>
#include <vector>

namespace {
std::string utf8(const QString &value)
{
    const QByteArray bytes = value.toUtf8();
    return std::string(bytes.constData(), static_cast<size_t>(bytes.size()));
}

QString text(const std::string &value)
{
    return QString::fromUtf8(value.data(), static_cast<int>(value.size()));
}

WmsOrder toQtOrder(const wms::Order &source)
{
    WmsOrder order;
    order.id = source.id;
    order.orderNo = text(source.orderNo);
    order.recipientName = text(source.recipientName);
    order.phone = text(source.phone);
    order.address = text(source.address);
    order.shelfPrimary = text(source.shelfPrimary);
    order.shelfSecondary = text(source.shelfSecondary);
    order.status = static_cast<quint8>(source.status);
    order.inboundAtMs = source.inboundAtMs;
    order.outboundAtMs = source.outboundAtMs;
    order.deletedAtMs = source.deletedAtMs;
    order.createdAtMs = source.createdAtMs;
    order.updatedAtMs = source.updatedAtMs;
    order.rowVersion = source.rowVersion;
    return order;
}

struct PendingRequest {
    wms::OpCode opcode = wms::OpCode::Ping;
    QString operation;
    qint64 deadlineMs = 0;
};
}

class WmsClientWorker final : public QObject
{
    Q_OBJECT

public:
    explicit WmsClientWorker(WmsConfiguration configuration)
        : configuration_(std::move(configuration))
    {
        socket_ = new QTcpSocket(this);
        reconnectTimer_ = new QTimer(this);
        reconnectTimer_->setSingleShot(true);
        heartbeatTimer_ = new QTimer(this);
        heartbeatTimer_->setInterval(10000);
        requestTimer_ = new QTimer(this);
        requestTimer_->setInterval(500);
        connectTimer_ = new QTimer(this);
        connectTimer_->setSingleShot(true);

        connect(socket_, &QTcpSocket::connected, this, &WmsClientWorker::onConnected);
        connect(
            socket_, &QTcpSocket::disconnected,
            this, &WmsClientWorker::onDisconnected);
        connect(socket_, &QTcpSocket::readyRead, this, &WmsClientWorker::onReadyRead);
        connect(
            socket_, &QTcpSocket::errorOccurred,
            this, &WmsClientWorker::onSocketError);
        connect(
            reconnectTimer_, &QTimer::timeout,
            this, [this]() { startConnection(false); });
        connect(
            heartbeatTimer_, &QTimer::timeout,
            this, &WmsClientWorker::sendPing);
        connect(
            requestTimer_, &QTimer::timeout,
            this, &WmsClientWorker::checkTimeouts);
        connect(connectTimer_, &QTimer::timeout, this, [this]() {
            if (socket_->state() == QAbstractSocket::ConnectingState) {
                emit operationFailed(
                    QStringLiteral("connect"), QStringLiteral("连接 WMS 服务超时"));
                socket_->abort();
            }
        });
    }

    void connectToServer()
    {
        desiredConnected_ = true;
        reconnectDelaySeconds_ = 1;
        startConnection(true);
    }

    void disconnectFromServer()
    {
        desiredConnected_ = false;
        reconnectTimer_->stop();
        heartbeatTimer_->stop();
        requestTimer_->stop();
        connectTimer_->stop();
        failPending(QStringLiteral("连接已关闭"));
        socket_->abort();
        setState(WmsConnectionState::Disconnected, QStringLiteral("已断开"));
    }

    void shutdown()
    {
        disconnectFromServer();
    }

    void createInbound(const WmsOrder &order)
    {
        wms::ByteWriter writer;
        if (!writer.writeStringU8(utf8(order.orderNo))
            || !writer.writeStringU8(utf8(order.recipientName))
            || !writer.writeStringU8(utf8(order.phone))
            || !writer.writeStringU16(utf8(order.address))
            || !writer.writeStringU8(utf8(order.shelfPrimary))
            || !writer.writeStringU8(utf8(order.shelfSecondary))) {
            emit operationFailed(
                QStringLiteral("inbound"), QStringLiteral("订单字段超过协议长度限制"));
            return;
        }
        sendRequest(
            wms::OpCode::CreateInbound, writer.take(), QStringLiteral("inbound"));
    }

    void getOrder(const QString &orderNo)
    {
        wms::ByteWriter writer;
        if (!writer.writeStringU8(utf8(orderNo))) {
            emit operationFailed(
                QStringLiteral("query"), QStringLiteral("订单号超过协议长度限制"));
            return;
        }
        sendRequest(wms::OpCode::GetOrder, writer.take(), QStringLiteral("query"));
    }

    void listOrders(quint8 statusMask, quint16 limit, quint32 offset)
    {
        wms::ByteWriter writer;
        writer.writeU8(statusMask);
        writer.writeU16(limit);
        writer.writeU32(offset);
        sendRequest(wms::OpCode::ListOrders, writer.take(), QStringLiteral("list"));
    }

    void updateOrder(const WmsOrder &order, quint8 fieldMask)
    {
        wms::ByteWriter writer;
        if (!writer.writeStringU8(utf8(order.orderNo))) {
            emit operationFailed(
                QStringLiteral("update"), QStringLiteral("订单号超过协议长度限制"));
            return;
        }
        writer.writeU32(order.rowVersion);
        writer.writeU8(fieldMask);
        bool valid = true;
        if (fieldMask & wms::UpdateRecipientName) {
            valid = valid && writer.writeStringU8(utf8(order.recipientName));
        }
        if (fieldMask & wms::UpdatePhone) {
            valid = valid && writer.writeStringU8(utf8(order.phone));
        }
        if (fieldMask & wms::UpdateAddress) {
            valid = valid && writer.writeStringU16(utf8(order.address));
        }
        if (fieldMask & wms::UpdateShelfPrimary) {
            valid = valid && writer.writeStringU8(utf8(order.shelfPrimary));
        }
        if (fieldMask & wms::UpdateShelfSecondary) {
            valid = valid && writer.writeStringU8(utf8(order.shelfSecondary));
        }
        if (!valid) {
            emit operationFailed(
                QStringLiteral("update"), QStringLiteral("订单字段超过协议长度限制"));
            return;
        }
        sendRequest(wms::OpCode::UpdateOrder, writer.take(), QStringLiteral("update"));
    }

    void markOutbound(const QString &orderNo, quint32 rowVersion)
    {
        sendStateRequest(
            wms::OpCode::MarkOutbound,
            orderNo,
            rowVersion,
            QStringLiteral("outbound"));
    }

    void deleteOrder(const QString &orderNo, quint32 rowVersion)
    {
        sendStateRequest(
            wms::OpCode::DeleteOrder,
            orderNo,
            rowVersion,
            QStringLiteral("delete"));
    }

signals:
    void connectionStateChanged(WmsConnectionState state, const QString &message);
    void orderReceived(const WmsOrder &order, const QString &operation);
    void ordersReceived(const QVector<WmsOrder> &orders, quint32 total);
    void operationFailed(const QString &operation, const QString &message);

private:
    void startConnection(bool manual)
    {
        if (!desiredConnected_) {
            return;
        }
        reconnectTimer_->stop();
        if (socket_->state() != QAbstractSocket::UnconnectedState) {
            socket_->abort();
        }
        setState(
            manual ? WmsConnectionState::Connecting : WmsConnectionState::Reconnecting,
            QStringLiteral("正在连接 %1:%2")
                .arg(configuration_.host)
                .arg(configuration_.port));
        socket_->connectToHost(configuration_.host, configuration_.port);
        connectTimer_->start(configuration_.connectTimeoutMs);
    }

    void onConnected()
    {
        connectTimer_->stop();
        reconnectTimer_->stop();
        reconnectDelaySeconds_ = 1;
        setState(
            WmsConnectionState::Connected,
            QStringLiteral("已连接 %1:%2")
                .arg(configuration_.host)
                .arg(configuration_.port));
        heartbeatTimer_->start();
        requestTimer_->start();
        sendPing();
    }

    void onDisconnected()
    {
        connectTimer_->stop();
        heartbeatTimer_->stop();
        requestTimer_->stop();
        failPending(QStringLiteral("WMS 连接已断开"));
        if (!desiredConnected_) {
            setState(WmsConnectionState::Disconnected, QStringLiteral("已断开"));
            return;
        }
        scheduleReconnect();
    }

    void onSocketError(QAbstractSocket::SocketError)
    {
        if (desiredConnected_) {
            setState(
                WmsConnectionState::Reconnecting,
                QStringLiteral("连接错误：%1").arg(socket_->errorString()));
        }
    }

    void scheduleReconnect()
    {
        setState(
            WmsConnectionState::Reconnecting,
            QStringLiteral("%1 秒后重连").arg(reconnectDelaySeconds_));
        reconnectTimer_->start(reconnectDelaySeconds_ * 1000);
        reconnectDelaySeconds_ = std::min(reconnectDelaySeconds_ * 2, 30);
    }

    void sendPing()
    {
        sendRequest(wms::OpCode::Ping, {}, QString());
    }

    void sendStateRequest(
        wms::OpCode opcode,
        const QString &orderNo,
        quint32 rowVersion,
        const QString &operation)
    {
        wms::ByteWriter writer;
        if (!writer.writeStringU8(utf8(orderNo))) {
            emit operationFailed(operation, QStringLiteral("订单号超过协议长度限制"));
            return;
        }
        writer.writeU32(rowVersion);
        sendRequest(opcode, writer.take(), operation);
    }

    void sendRequest(
        wms::OpCode opcode,
        std::vector<std::uint8_t> payload,
        const QString &operation)
    {
        if (socket_->state() != QAbstractSocket::ConnectedState) {
            if (!operation.isEmpty()) {
                emit operationFailed(operation, QStringLiteral("WMS 服务尚未连接"));
            }
            return;
        }
        wms::Frame frame;
        frame.opcode = opcode;
        frame.requestId = nextRequestId_++;
        if (frame.requestId == 0) {
            frame.requestId = nextRequestId_++;
        }
        frame.payload = std::move(payload);
        const std::vector<std::uint8_t> bytes = wms::encodeFrame(frame);
        if (bytes.empty()) {
            emit operationFailed(operation, QStringLiteral("请求编码失败"));
            return;
        }
        PendingRequest pending;
        pending.opcode = opcode;
        pending.operation = operation;
        pending.deadlineMs =
            QDateTime::currentMSecsSinceEpoch() + configuration_.requestTimeoutMs;
        pending_.insert(frame.requestId, pending);
        socket_->write(
            reinterpret_cast<const char *>(&bytes[0]),
            static_cast<qint64>(bytes.size()));
    }

    void onReadyRead()
    {
        receiveBuffer_.append(socket_->readAll());
        while (!receiveBuffer_.isEmpty()) {
            const std::vector<std::uint8_t> bytes(
                reinterpret_cast<const std::uint8_t *>(receiveBuffer_.constData()),
                reinterpret_cast<const std::uint8_t *>(receiveBuffer_.constData())
                    + receiveBuffer_.size());
            wms::Frame frame;
            std::size_t consumed = 0;
            std::string error;
            const wms::DecodeResult result =
                wms::decodeFrame(bytes, frame, consumed, error);
            if (result == wms::DecodeResult::NeedMoreData) {
                return;
            }
            if (result == wms::DecodeResult::InvalidFrame) {
                emit operationFailed(
                    QStringLiteral("protocol"), text(error));
                socket_->abort();
                return;
            }
            receiveBuffer_.remove(0, static_cast<qsizetype>(consumed));
            handleResponse(frame);
        }
    }

    void handleResponse(const wms::Frame &frame)
    {
        const QHash<quint32, PendingRequest>::iterator found =
            pending_.find(frame.requestId);
        if (found == pending_.end()) {
            return;
        }
        const PendingRequest pending = found.value();
        pending_.erase(found);
        if (!(frame.flags & wms::FrameResponse)) {
            socket_->abort();
            return;
        }
        wms::ByteReader reader(frame.payload);
        if (frame.flags & wms::FrameError) {
            wms::ErrorPayload error;
            const QString message = wms::decodeError(reader, error)
                ? text(error.message)
                : QStringLiteral("服务端返回无效错误响应");
            if (!pending.operation.isEmpty()) {
                emit operationFailed(pending.operation, message);
            }
            return;
        }
        if (pending.opcode == wms::OpCode::Ping) {
            return;
        }
        if (pending.opcode == wms::OpCode::ListOrders) {
            std::uint32_t total = 0;
            std::uint16_t count = 0;
            QVector<WmsOrder> orders;
            if (!reader.readU32(total) || !reader.readU16(count)) {
                emit operationFailed(pending.operation, QStringLiteral("列表响应无效"));
                return;
            }
            orders.reserve(count);
            for (std::uint16_t i = 0; i < count; ++i) {
                wms::Order order;
                if (!wms::decodeOrder(reader, order)) {
                    emit operationFailed(
                        pending.operation, QStringLiteral("订单列表响应不完整"));
                    return;
                }
                orders.append(toQtOrder(order));
            }
            emit ordersReceived(orders, total);
            return;
        }

        wms::Order order;
        if (!wms::decodeOrder(reader, order) || reader.remaining() != 0) {
            emit operationFailed(pending.operation, QStringLiteral("订单响应无效"));
            return;
        }
        emit orderReceived(toQtOrder(order), pending.operation);
    }

    void checkTimeouts()
    {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        QStringList failedOperations;
        bool expired = false;
        for (QHash<quint32, PendingRequest>::const_iterator it = pending_.constBegin();
             it != pending_.constEnd();
             ++it) {
            if (it.value().deadlineMs <= now) {
                expired = true;
                if (!it.value().operation.isEmpty()) {
                    failedOperations.append(it.value().operation);
                }
            }
        }
        if (!expired) {
            return;
        }
        for (const QString &operation : failedOperations) {
            emit operationFailed(operation, QStringLiteral("WMS 请求超时"));
        }
        socket_->abort();
    }

    void failPending(const QString &message)
    {
        for (QHash<quint32, PendingRequest>::const_iterator it = pending_.constBegin();
             it != pending_.constEnd();
             ++it) {
            if (!it.value().operation.isEmpty()) {
                emit operationFailed(it.value().operation, message);
            }
        }
        pending_.clear();
        receiveBuffer_.clear();
    }

    void setState(WmsConnectionState state, const QString &message)
    {
        if (state_ == state && lastStateMessage_ == message) {
            return;
        }
        state_ = state;
        lastStateMessage_ = message;
        emit connectionStateChanged(state, message);
    }

    WmsConfiguration configuration_;
    QTcpSocket *socket_ = nullptr;
    QTimer *reconnectTimer_ = nullptr;
    QTimer *heartbeatTimer_ = nullptr;
    QTimer *requestTimer_ = nullptr;
    QTimer *connectTimer_ = nullptr;
    QByteArray receiveBuffer_;
    QHash<quint32, PendingRequest> pending_;
    quint32 nextRequestId_ = 1;
    int reconnectDelaySeconds_ = 1;
    bool desiredConnected_ = false;
    WmsConnectionState state_ = WmsConnectionState::Disconnected;
    QString lastStateMessage_;
};

WmsClient::WmsClient(WmsConfiguration configuration, QObject *parent)
    : QObject(parent),
      worker_(new WmsClientWorker(std::move(configuration)))
{
    qRegisterMetaType<WmsOrder>("WmsOrder");
    qRegisterMetaType<QVector<WmsOrder>>("QVector<WmsOrder>");
    qRegisterMetaType<WmsConnectionState>("WmsConnectionState");
    worker_->moveToThread(&ioThread_);
    connect(
        &ioThread_, &QThread::finished,
        worker_, &QObject::deleteLater);
    connect(
        worker_, &WmsClientWorker::connectionStateChanged,
        this, &WmsClient::connectionStateChanged);
    connect(
        worker_, &WmsClientWorker::orderReceived,
        this, &WmsClient::orderReceived);
    connect(
        worker_, &WmsClientWorker::ordersReceived,
        this, &WmsClient::ordersReceived);
    connect(
        worker_, &WmsClientWorker::operationFailed,
        this, &WmsClient::operationFailed);
    ioThread_.start();
}

WmsClient::~WmsClient()
{
    if (worker_ && ioThread_.isRunning()) {
        QMetaObject::invokeMethod(
            worker_, [this]() { worker_->shutdown(); },
            Qt::BlockingQueuedConnection);
    }
    ioThread_.quit();
    ioThread_.wait();
}

void WmsClient::connectToServer()
{
    QMetaObject::invokeMethod(
        worker_, [this]() { worker_->connectToServer(); }, Qt::QueuedConnection);
}

void WmsClient::disconnectFromServer()
{
    QMetaObject::invokeMethod(
        worker_, [this]() { worker_->disconnectFromServer(); }, Qt::QueuedConnection);
}

void WmsClient::createInbound(const WmsOrder &order)
{
    QMetaObject::invokeMethod(
        worker_, [this, order]() { worker_->createInbound(order); },
        Qt::QueuedConnection);
}

void WmsClient::getOrder(const QString &orderNo)
{
    QMetaObject::invokeMethod(
        worker_, [this, orderNo]() { worker_->getOrder(orderNo); },
        Qt::QueuedConnection);
}

void WmsClient::listOrders(quint8 statusMask, quint16 limit, quint32 offset)
{
    QMetaObject::invokeMethod(
        worker_,
        [this, statusMask, limit, offset]() {
            worker_->listOrders(statusMask, limit, offset);
        },
        Qt::QueuedConnection);
}

void WmsClient::updateOrder(const WmsOrder &order, quint8 fieldMask)
{
    QMetaObject::invokeMethod(
        worker_, [this, order, fieldMask]() {
            worker_->updateOrder(order, fieldMask);
        },
        Qt::QueuedConnection);
}

void WmsClient::markOutbound(const QString &orderNo, quint32 rowVersion)
{
    QMetaObject::invokeMethod(
        worker_, [this, orderNo, rowVersion]() {
            worker_->markOutbound(orderNo, rowVersion);
        },
        Qt::QueuedConnection);
}

void WmsClient::deleteOrder(const QString &orderNo, quint32 rowVersion)
{
    QMetaObject::invokeMethod(
        worker_, [this, orderNo, rowVersion]() {
            worker_->deleteOrder(orderNo, rowVersion);
        },
        Qt::QueuedConnection);
}

#include "WmsClient.moc"
