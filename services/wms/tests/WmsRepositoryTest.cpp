#include "wms_server/order_repository.hpp"

#include <cassert>
#include <cstdio>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>

int main()
{
    const std::string path =
        "/tmp/express-wms-repository-" + std::to_string(::getpid()) + ".db";
    std::remove(path.c_str());

    wms_server::OrderRepository repository(path);
    std::string error;
    assert(repository.initialize(error));

    wms::Order automaticOrder;
    automaticOrder.orderNo = "AUTO-ONLY-001";
    wms_server::RepositoryResult automaticCreated =
        repository.createInbound(automaticOrder);
    assert(automaticCreated.ok());
    assert(automaticCreated.order.recipientName.empty());

    wms::Order order;
    order.orderNo = "ORDER-001";
    order.recipientName = "Alice";
    order.phone = "13800138000";
    order.address = "Shanghai";
    order.shelfPrimary = "A";
    order.shelfSecondary = "A-01";

    wms_server::RepositoryResult created = repository.createInbound(order);
    assert(created.ok());
    assert(created.order.status == wms::OrderStatus::Inbound);
    assert(created.order.rowVersion == 1);
    assert(
        repository.createInbound(order).code == wms::ErrorCode::DuplicateOrder);

    wms::Order changes;
    changes.address = "Beijing";
    wms_server::RepositoryResult updated = repository.updateOrder(
        order.orderNo,
        created.order.rowVersion,
        wms::UpdateAddress,
        changes);
    assert(updated.ok());
    assert(updated.order.address == "Beijing");
    assert(updated.order.rowVersion == 2);
    assert(
        repository.updateOrder(
            order.orderNo, 1, wms::UpdateAddress, changes)
            .code
        == wms::ErrorCode::VersionConflict);

    wms_server::RepositoryResult outbound =
        repository.markOutbound(order.orderNo, updated.order.rowVersion);
    assert(outbound.ok());
    assert(outbound.order.status == wms::OrderStatus::Outbound);
    assert(repository.markOutbound(order.orderNo, 0).ok());

    wms::Order second = order;
    second.orderNo = "ORDER-002";
    wms_server::RepositoryResult secondCreated = repository.createInbound(second);
    assert(secondCreated.ok());
    wms_server::RepositoryResult deleted =
        repository.deleteOrder(second.orderNo, secondCreated.order.rowVersion);
    assert(deleted.ok());
    assert(deleted.order.status == wms::OrderStatus::Deleted);
    assert(
        repository.getOrder(second.orderNo, false).code
        == wms::ErrorCode::NotFound);

    std::vector<std::thread> writers;
    for (int i = 0; i < 8; ++i) {
        writers.push_back(std::thread([&repository, order, i]() mutable {
            order.orderNo = "PARALLEL-" + std::to_string(i);
            assert(repository.createInbound(order).ok());
        }));
    }
    for (std::size_t i = 0; i < writers.size(); ++i) {
        writers[i].join();
    }
    const wms_server::RepositoryResult list = repository.listOrders(0, 100, 0);
    assert(list.ok());
    assert(list.total == 10);

    std::remove(path.c_str());
    std::remove((path + "-shm").c_str());
    std::remove((path + "-wal").c_str());
    return 0;
}
