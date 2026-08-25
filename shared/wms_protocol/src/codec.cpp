#include "wms/codec.hpp"

#include <limits>

namespace wms {
namespace {

void appendU16(std::vector<std::uint8_t> &out, std::uint16_t value)
{
    out.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
    out.push_back(static_cast<std::uint8_t>(value & 0xFF));
}

void appendU32(std::vector<std::uint8_t> &out, std::uint32_t value)
{
    out.push_back(static_cast<std::uint8_t>((value >> 24) & 0xFF));
    out.push_back(static_cast<std::uint8_t>((value >> 16) & 0xFF));
    out.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
    out.push_back(static_cast<std::uint8_t>(value & 0xFF));
}

std::uint16_t readU16At(const std::uint8_t *data)
{
    return static_cast<std::uint16_t>(
        (static_cast<std::uint16_t>(data[0]) << 8)
        | static_cast<std::uint16_t>(data[1]));
}

std::uint32_t readU32At(const std::uint8_t *data)
{
    return (static_cast<std::uint32_t>(data[0]) << 24)
        | (static_cast<std::uint32_t>(data[1]) << 16)
        | (static_cast<std::uint32_t>(data[2]) << 8)
        | static_cast<std::uint32_t>(data[3]);
}

} // namespace

void ByteWriter::writeU8(std::uint8_t value)
{
    data_.push_back(value);
}

void ByteWriter::writeU16(std::uint16_t value)
{
    appendU16(data_, value);
}

void ByteWriter::writeU32(std::uint32_t value)
{
    appendU32(data_, value);
}

void ByteWriter::writeU64(std::uint64_t value)
{
    writeU32(static_cast<std::uint32_t>(value >> 32));
    writeU32(static_cast<std::uint32_t>(value & 0xFFFFFFFFULL));
}

bool ByteWriter::writeStringU8(const std::string &value)
{
    if (value.size() > std::numeric_limits<std::uint8_t>::max()) {
        return false;
    }
    writeU8(static_cast<std::uint8_t>(value.size()));
    data_.insert(data_.end(), value.begin(), value.end());
    return true;
}

bool ByteWriter::writeStringU16(const std::string &value)
{
    if (value.size() > std::numeric_limits<std::uint16_t>::max()) {
        return false;
    }
    writeU16(static_cast<std::uint16_t>(value.size()));
    data_.insert(data_.end(), value.begin(), value.end());
    return true;
}

const std::vector<std::uint8_t> &ByteWriter::data() const
{
    return data_;
}

std::vector<std::uint8_t> ByteWriter::take()
{
    return data_;
}

ByteReader::ByteReader(const std::vector<std::uint8_t> &data)
    : data_(data.empty() ? 0 : &data[0]), size_(data.size()), offset_(0)
{
}

ByteReader::ByteReader(const std::uint8_t *data, std::size_t size)
    : data_(data), size_(size), offset_(0)
{
}

bool ByteReader::readU8(std::uint8_t &value)
{
    if (remaining() < 1) {
        return false;
    }
    value = data_[offset_++];
    return true;
}

bool ByteReader::readU16(std::uint16_t &value)
{
    if (remaining() < 2) {
        return false;
    }
    value = readU16At(data_ + offset_);
    offset_ += 2;
    return true;
}

bool ByteReader::readU32(std::uint32_t &value)
{
    if (remaining() < 4) {
        return false;
    }
    value = readU32At(data_ + offset_);
    offset_ += 4;
    return true;
}

bool ByteReader::readU64(std::uint64_t &value)
{
    std::uint32_t high = 0;
    std::uint32_t low = 0;
    if (!readU32(high) || !readU32(low)) {
        return false;
    }
    value = (static_cast<std::uint64_t>(high) << 32) | low;
    return true;
}

bool ByteReader::readStringU8(std::string &value)
{
    std::uint8_t length = 0;
    if (!readU8(length) || remaining() < length) {
        return false;
    }
    value.assign(
        reinterpret_cast<const char *>(data_ + offset_),
        static_cast<std::size_t>(length));
    offset_ += length;
    return true;
}

bool ByteReader::readStringU16(std::string &value)
{
    std::uint16_t length = 0;
    if (!readU16(length) || remaining() < length) {
        return false;
    }
    value.assign(
        reinterpret_cast<const char *>(data_ + offset_),
        static_cast<std::size_t>(length));
    offset_ += length;
    return true;
}

std::size_t ByteReader::remaining() const
{
    return offset_ <= size_ ? size_ - offset_ : 0;
}

std::uint32_t crc32(const std::uint8_t *data, std::size_t size)
{
    std::uint32_t crc = 0xFFFFFFFFU;
    for (std::size_t i = 0; i < size; ++i) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; ++bit) {
            const std::uint32_t mask =
                static_cast<std::uint32_t>(-(static_cast<int>(crc & 1U)));
            crc = (crc >> 1) ^ (0xEDB88320U & mask);
        }
    }
    return ~crc;
}

std::vector<std::uint8_t> encodeFrame(const Frame &frame)
{
    if (frame.payload.size() > kMaxPayloadSize) {
        return std::vector<std::uint8_t>();
    }

    std::vector<std::uint8_t> output;
    output.reserve(kFrameHeaderSize + frame.payload.size() + kFrameChecksumSize);
    appendU16(output, kMagic);
    output.push_back(static_cast<std::uint8_t>(
        (kProtocolVersion << 4) | (frame.flags & 0x0F)));
    output.push_back(static_cast<std::uint8_t>(frame.opcode));
    appendU32(output, frame.requestId);
    appendU32(output, static_cast<std::uint32_t>(frame.payload.size()));
    output.insert(output.end(), frame.payload.begin(), frame.payload.end());
    appendU32(output, crc32(output.empty() ? 0 : &output[0], output.size()));
    return output;
}

DecodeResult decodeFrame(
    const std::vector<std::uint8_t> &buffer,
    Frame &frame,
    std::size_t &consumed,
    std::string &error)
{
    consumed = 0;
    error.clear();
    if (buffer.size() < kFrameHeaderSize) {
        return DecodeResult::NeedMoreData;
    }
    if (readU16At(&buffer[0]) != kMagic) {
        error = "invalid frame magic";
        return DecodeResult::InvalidFrame;
    }

    const std::uint8_t versionFlags = buffer[2];
    if ((versionFlags >> 4) != kProtocolVersion) {
        error = "unsupported protocol version";
        return DecodeResult::InvalidFrame;
    }
    const std::uint32_t payloadLength = readU32At(&buffer[8]);
    if (payloadLength > kMaxPayloadSize) {
        error = "payload exceeds protocol limit";
        return DecodeResult::InvalidFrame;
    }
    const std::size_t frameSize =
        kFrameHeaderSize + payloadLength + kFrameChecksumSize;
    if (buffer.size() < frameSize) {
        return DecodeResult::NeedMoreData;
    }

    const std::uint32_t expected =
        readU32At(&buffer[kFrameHeaderSize + payloadLength]);
    const std::uint32_t actual = crc32(&buffer[0], kFrameHeaderSize + payloadLength);
    if (expected != actual) {
        error = "frame checksum mismatch";
        return DecodeResult::InvalidFrame;
    }

    frame.flags = static_cast<std::uint8_t>(versionFlags & 0x0F);
    frame.opcode = static_cast<OpCode>(buffer[3]);
    frame.requestId = readU32At(&buffer[4]);
    frame.payload.assign(
        buffer.begin() + static_cast<std::ptrdiff_t>(kFrameHeaderSize),
        buffer.begin() + static_cast<std::ptrdiff_t>(kFrameHeaderSize + payloadLength));
    consumed = frameSize;
    return DecodeResult::Ok;
}

bool encodeOrder(const Order &order, ByteWriter &writer)
{
    writer.writeU64(order.id);
    if (!writer.writeStringU8(order.orderNo)
        || !writer.writeStringU8(order.recipientName)
        || !writer.writeStringU8(order.phone)
        || !writer.writeStringU16(order.address)
        || !writer.writeStringU8(order.shelfPrimary)
        || !writer.writeStringU8(order.shelfSecondary)) {
        return false;
    }
    writer.writeU8(static_cast<std::uint8_t>(order.status));
    writer.writeU64(order.inboundAtMs);
    writer.writeU64(order.outboundAtMs);
    writer.writeU64(order.deletedAtMs);
    writer.writeU64(order.createdAtMs);
    writer.writeU64(order.updatedAtMs);
    writer.writeU32(order.rowVersion);
    return true;
}

bool decodeOrder(ByteReader &reader, Order &order)
{
    std::uint8_t status = 0;
    const bool decoded = reader.readU64(order.id)
        && reader.readStringU8(order.orderNo)
        && reader.readStringU8(order.recipientName)
        && reader.readStringU8(order.phone)
        && reader.readStringU16(order.address)
        && reader.readStringU8(order.shelfPrimary)
        && reader.readStringU8(order.shelfSecondary)
        && reader.readU8(status)
        && reader.readU64(order.inboundAtMs)
        && reader.readU64(order.outboundAtMs)
        && reader.readU64(order.deletedAtMs)
        && reader.readU64(order.createdAtMs)
        && reader.readU64(order.updatedAtMs)
        && reader.readU32(order.rowVersion);
    if (!decoded || status < static_cast<std::uint8_t>(OrderStatus::Inbound)
        || status > static_cast<std::uint8_t>(OrderStatus::Deleted)) {
        return false;
    }
    order.status = static_cast<OrderStatus>(status);
    return true;
}

bool encodeError(const ErrorPayload &error, ByteWriter &writer)
{
    writer.writeU16(static_cast<std::uint16_t>(error.code));
    return writer.writeStringU16(error.message);
}

bool decodeError(ByteReader &reader, ErrorPayload &error)
{
    std::uint16_t code = 0;
    if (!reader.readU16(code) || !reader.readStringU16(error.message)) {
        return false;
    }
    error.code = static_cast<ErrorCode>(code);
    return true;
}

} // namespace wms
