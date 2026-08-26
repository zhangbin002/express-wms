#pragma once

#include <QObject>
#include <QThread>
#include <QVector>

struct WmsConfiguration
{
    QString host = QStringLiteral("127.0.0.1");
    quint16 port = 9090;
    int connectTimeoutMs = 5000;
    int requestTimeoutMs = 10000;
    QString loginUsername = QStringLiteral("admin");
    QString loginPassword = QStringLiteral("wms123456");
    QString orderNoRegex =
        QStringLiteral("([A-Z0-9][A-Z0-9_-]{5,63})");
    int scanIntervalMs = 1000;
    int autoOperationCooldownMs = 5000;
    QString defaultScanMode = QStringLiteral("inbound");
};

enum class WmsConnectionState
{
    Disconnected,
    Connecting,
    Connected,
    Reconnecting,
};

struct WmsOrder
{
    quint64 id = 0;
    QString orderNo;
    QString recipientName;
    QString phone;
    QString address;
    QString shelfPrimary;
    QString shelfSecondary;
    quint8 status = 1;
    quint64 inboundAtMs = 0;
    quint64 outboundAtMs = 0;
    quint64 deletedAtMs = 0;
    quint64 createdAtMs = 0;
    quint64 updatedAtMs = 0;
    quint32 rowVersion = 0;
};

Q_DECLARE_METATYPE(WmsOrder)
Q_DECLARE_METATYPE(QVector<WmsOrder>)
Q_DECLARE_METATYPE(WmsConnectionState)

class WmsClientWorker;

class WmsClient final : public QObject
{
    Q_OBJECT

public:
    explicit WmsClient(WmsConfiguration configuration, QObject *parent = nullptr);
    ~WmsClient() override;

    void connectToServer();
    void disconnectFromServer();
    void createInbound(const WmsOrder &order);
    void getOrder(const QString &orderNo);
    void listOrders(quint8 statusMask = 0, quint16 limit = 100, quint32 offset = 0);
    void updateOrder(const WmsOrder &order, quint8 fieldMask);
    void markOutbound(const QString &orderNo, quint32 rowVersion);
    void deleteOrder(const QString &orderNo, quint32 rowVersion);

signals:
    void connectionStateChanged(WmsConnectionState state, const QString &message);
    void orderReceived(const WmsOrder &order, const QString &operation);
    void ordersReceived(const QVector<WmsOrder> &orders, quint32 total);
    void operationFailed(const QString &operation, const QString &message);

private:
    QThread ioThread_;
    WmsClientWorker *worker_ = nullptr;
};
