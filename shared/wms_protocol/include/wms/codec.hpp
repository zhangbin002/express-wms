#pragma once

#include "wms/protocol.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace wms {

class ByteWriter
{
public:
    void writeU8(std::uint8_t value);
    void writeU16(std::uint16_t value);
    void writeU32(std::uint32_t value);
    void writeU64(std::uint64_t value);
    bool writeStringU8(const std::string &value);
    bool writeStringU16(const std::string &value);

    const std::vector<std::uint8_t> &data() const;
    std::vector<std::uint8_t> take();

private:
    std::vector<std::uint8_t> data_;
};

class ByteReader
{
public:
    explicit ByteReader(const std::vector<std::uint8_t> &data);
    ByteReader(const std::uint8_t *data, std::size_t size);

    bool readU8(std::uint8_t &value);
    bool readU16(std::uint16_t &value);
    bool readU32(std::uint32_t &value);
    bool readU64(std::uint64_t &value);
    bool readStringU8(std::string &value);
    bool readStringU16(std::string &value);
    std::size_t remaining() const;

private:
    const std::uint8_t *data_;
    std::size_t size_;
    std::size_t offset_;
};

struct Frame {
    std::uint8_t flags;
    OpCode opcode;
    std::uint32_t requestId;
    std::vector<std::uint8_t> payload;

    Frame() : flags(0), opcode(OpCode::Ping), requestId(0) {}
};

enum class DecodeResult {
    Ok,
    NeedMoreData,
    InvalidFrame,
};

std::uint32_t crc32(const std::uint8_t *data, std::size_t size);
std::vector<std::uint8_t> encodeFrame(const Frame &frame);
DecodeResult decodeFrame(
    const std::vector<std::uint8_t> &buffer,
    Frame &frame,
    std::size_t &consumed,
    std::string &error);

bool encodeOrder(const Order &order, ByteWriter &writer);
bool decodeOrder(ByteReader &reader, Order &order);
bool encodeError(const ErrorPayload &error, ByteWriter &writer);
bool decodeError(ByteReader &reader, ErrorPayload &error);

} // namespace wms
