#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace wms {

static const std::uint16_t kMagic = 0x574D;
static const std::uint8_t kProtocolVersion = 1;
static const std::uint32_t kMaxPayloadSize = 1024U * 1024U;
static const std::size_t kFrameHeaderSize = 12;
static const std::size_t kFrameChecksumSize = 4;

enum FrameFlag {
    FrameResponse = 0x01,
    FrameError = 0x02,
    FrameMore = 0x04,
};

enum class OpCode : std::uint8_t {
    Ping = 0x01,
    CreateInbound = 0x10,
    GetOrder = 0x11,
    ListOrders = 0x12,
    UpdateOrder = 0x13,
    MarkOutbound = 0x14,
    DeleteOrder = 0x15,
};

enum class ErrorCode : std::uint16_t {
    Success = 0,
    InvalidArgument = 1,
    NotFound = 2,
    DuplicateOrder = 3,
    StateConflict = 4,
    VersionConflict = 5,
    DatabaseBusy = 6,
    ProtocolError = 7,
    InternalError = 8,
};

enum class OrderStatus : std::uint8_t {
    Inbound = 1,
    Outbound = 2,
    Deleted = 3,
};

enum UpdateField : std::uint8_t {
    UpdateRecipientName = 0x01,
    UpdatePhone = 0x02,
    UpdateAddress = 0x04,
    UpdateShelfPrimary = 0x08,
    UpdateShelfSecondary = 0x10,
};

struct Order {
    std::uint64_t id;
    std::string orderNo;
    std::string recipientName;
    std::string phone;
    std::string address;
    std::string shelfPrimary;
    std::string shelfSecondary;
    OrderStatus status;
    std::uint64_t inboundAtMs;
    std::uint64_t outboundAtMs;
    std::uint64_t deletedAtMs;
    std::uint64_t createdAtMs;
    std::uint64_t updatedAtMs;
    std::uint32_t rowVersion;

    Order()
        : id(0),
          status(OrderStatus::Inbound),
          inboundAtMs(0),
          outboundAtMs(0),
          deletedAtMs(0),
          createdAtMs(0),
          updatedAtMs(0),
          rowVersion(0)
    {
    }
};

struct ErrorPayload {
    ErrorCode code;
    std::string message;

    ErrorPayload() : code(ErrorCode::Success) {}
};

} // namespace wms
