#include "wms/codec.hpp"

#include <cassert>
#include <string>
#include <vector>

int main()
{
    const std::string crcVector = "123456789";
    assert(
        wms::crc32(
            reinterpret_cast<const std::uint8_t *>(crcVector.data()),
            crcVector.size())
        == 0xCBF43926U);

    wms::Order source;
    source.id = 42;
    source.orderNo = "ORDER-001";
    source.recipientName = "Zhang San";
    source.phone = "13800138000";
    source.address = "Shanghai";
    source.shelfPrimary = "A";
    source.shelfSecondary = "A-01";
    source.status = wms::OrderStatus::Inbound;
    source.inboundAtMs = 1000;
    source.createdAtMs = 900;
    source.updatedAtMs = 1000;
    source.rowVersion = 3;

    wms::ByteWriter payload;
    assert(wms::encodeOrder(source, payload));

    wms::Frame outgoing;
    outgoing.opcode = wms::OpCode::GetOrder;
    outgoing.flags = wms::FrameResponse;
    outgoing.requestId = 0x01020304;
    outgoing.payload = payload.take();

    const std::vector<std::uint8_t> encoded = wms::encodeFrame(outgoing);
    assert(encoded.size() > wms::kFrameHeaderSize + wms::kFrameChecksumSize);
    assert(encoded[0] == 0x57 && encoded[1] == 0x4D);
    assert(encoded[2] == 0x11);
    assert(encoded[3] == static_cast<std::uint8_t>(wms::OpCode::GetOrder));

    std::vector<std::uint8_t> partial(encoded.begin(), encoded.begin() + 8);
    wms::Frame decoded;
    std::size_t consumed = 0;
    std::string error;
    assert(
        wms::decodeFrame(partial, decoded, consumed, error)
        == wms::DecodeResult::NeedMoreData);

    assert(
        wms::decodeFrame(encoded, decoded, consumed, error)
        == wms::DecodeResult::Ok);
    assert(consumed == encoded.size());
    assert(decoded.requestId == outgoing.requestId);
    assert(decoded.flags == wms::FrameResponse);

    wms::ByteReader reader(decoded.payload);
    wms::Order result;
    assert(wms::decodeOrder(reader, result));
    assert(reader.remaining() == 0);
    assert(result.orderNo == source.orderNo);
    assert(result.phone == source.phone);
    assert(result.rowVersion == source.rowVersion);

    std::vector<std::uint8_t> corrupted = encoded;
    corrupted[12] ^= 0x01;
    assert(
        wms::decodeFrame(corrupted, decoded, consumed, error)
        == wms::DecodeResult::InvalidFrame);

    std::vector<std::uint8_t> sticky = encoded;
    sticky.insert(sticky.end(), encoded.begin(), encoded.end());
    assert(
        wms::decodeFrame(sticky, decoded, consumed, error)
        == wms::DecodeResult::Ok);
    assert(consumed == encoded.size());
    sticky.erase(sticky.begin(), sticky.begin() + static_cast<std::ptrdiff_t>(consumed));
    assert(
        wms::decodeFrame(sticky, decoded, consumed, error)
        == wms::DecodeResult::Ok);
    return 0;
}
