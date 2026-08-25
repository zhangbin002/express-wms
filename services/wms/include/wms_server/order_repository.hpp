#pragma once

#include "wms/protocol.hpp"

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace wms_server {

struct RepositoryResult {
    wms::ErrorCode code;
    std::string message;
    wms::Order order;
    std::vector<wms::Order> orders;
    std::uint32_t total;

    RepositoryResult() : code(wms::ErrorCode::Success), total(0) {}
    bool ok() const { return code == wms::ErrorCode::Success; }
};

class OrderRepository
{
public:
    explicit OrderRepository(const std::string &databasePath);

    bool initialize(std::string &error);
    RepositoryResult createInbound(const wms::Order &order);
    RepositoryResult getOrder(const std::string &orderNo, bool includeDeleted);
    RepositoryResult listOrders(
        std::uint8_t statusMask,
        std::uint16_t limit,
        std::uint32_t offset);
    RepositoryResult updateOrder(
        const std::string &orderNo,
        std::uint32_t expectedVersion,
        std::uint8_t fieldMask,
        const wms::Order &values);
    RepositoryResult markOutbound(
        const std::string &orderNo,
        std::uint32_t expectedVersion);
    RepositoryResult deleteOrder(
        const std::string &orderNo,
        std::uint32_t expectedVersion);

private:
    RepositoryResult changeStatus(
        const std::string &orderNo,
        std::uint32_t expectedVersion,
        wms::OrderStatus targetStatus);

    std::string databasePath_;
    std::mutex writeMutex_;
};

} // namespace wms_server
