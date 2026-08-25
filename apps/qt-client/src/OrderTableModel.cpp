#include "OrderTableModel.h"

#include <QDateTime>

namespace {
QString statusText(quint8 status)
{
    switch (status) {
    case 1:
        return QStringLiteral("未出库");
    case 2:
        return QStringLiteral("已出库");
    case 3:
        return QStringLiteral("已删除");
    default:
        return QStringLiteral("未知");
    }
}

QString timeText(quint64 milliseconds)
{
    return milliseconds == 0
        ? QString()
        : QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(milliseconds))
              .toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
}
}

OrderTableModel::OrderTableModel(QObject *parent)
    : QAbstractTableModel(parent)
{
}

int OrderTableModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : orders_.size();
}

int OrderTableModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

QVariant OrderTableModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= orders_.size()
        || role != Qt::DisplayRole) {
        return {};
    }
    const WmsOrder &order = orders_[index.row()];
    switch (index.column()) {
    case OrderNoColumn:
        return order.orderNo;
    case RecipientNameColumn:
        return order.recipientName;
    case PhoneColumn:
        return order.phone;
    case AddressColumn:
        return order.address;
    case ShelfPrimaryColumn:
        return order.shelfPrimary;
    case ShelfSecondaryColumn:
        return order.shelfSecondary;
    case StatusColumn:
        return statusText(order.status);
    case InboundTimeColumn:
        return timeText(order.inboundAtMs);
    case OutboundTimeColumn:
        return timeText(order.outboundAtMs);
    case VersionColumn:
        return order.rowVersion;
    default:
        return {};
    }
}

QVariant OrderTableModel::headerData(
    int section,
    Qt::Orientation orientation,
    int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole) {
        return QAbstractTableModel::headerData(section, orientation, role);
    }
    static const QStringList headers{
        QStringLiteral("订单号"),
        QStringLiteral("姓名"),
        QStringLiteral("手机号"),
        QStringLiteral("收货地址"),
        QStringLiteral("一级货架"),
        QStringLiteral("二级货架"),
        QStringLiteral("状态"),
        QStringLiteral("入库时间"),
        QStringLiteral("出库时间"),
        QStringLiteral("版本"),
    };
    return section >= 0 && section < headers.size() ? headers[section] : QVariant();
}

void OrderTableModel::setOrders(const QVector<WmsOrder> &orders)
{
    beginResetModel();
    orders_ = orders;
    endResetModel();
}

WmsOrder OrderTableModel::orderAt(int row) const
{
    return row >= 0 && row < orders_.size() ? orders_[row] : WmsOrder();
}
