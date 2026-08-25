#pragma once

#include "WmsClient.h"

#include <QAbstractTableModel>

class OrderTableModel final : public QAbstractTableModel
{
    Q_OBJECT

public:
    enum Column {
        OrderNoColumn,
        RecipientNameColumn,
        PhoneColumn,
        AddressColumn,
        ShelfPrimaryColumn,
        ShelfSecondaryColumn,
        StatusColumn,
        InboundTimeColumn,
        OutboundTimeColumn,
        VersionColumn,
        ColumnCount,
    };

    explicit OrderTableModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(
        int section,
        Qt::Orientation orientation,
        int role = Qt::DisplayRole) const override;

    void setOrders(const QVector<WmsOrder> &orders);
    WmsOrder orderAt(int row) const;

private:
    QVector<WmsOrder> orders_;
};
