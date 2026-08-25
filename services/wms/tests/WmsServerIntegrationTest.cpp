#include "wms/codec.hpp"
#include "wms_server/server.hpp"

#include <arpa/inet.h>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace {
bool transfer(
    std::uint16_t port,
    const wms::Frame &request,
    wms::Frame &response)
{
    const int socketFd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (socketFd < 0) {
        return false;
    }
    sockaddr_in address;
    std::memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    ::inet_pton(AF_INET, "127.0.0.1", &address.sin_addr);
    if (::connect(
            socketFd,
            reinterpret_cast<sockaddr *>(&address),
            sizeof(address))
        != 0) {
        ::close(socketFd);
        return false;
    }

    const std::vector<std::uint8_t> bytes = wms::encodeFrame(request);
    assert(::send(socketFd, &bytes[0], bytes.size(), 0)
           == static_cast<ssize_t>(bytes.size()));

    std::vector<std::uint8_t> incoming;
    incoming.resize(wms::kFrameHeaderSize);
    assert(::recv(socketFd, &incoming[0], incoming.size(), MSG_WAITALL)
           == static_cast<ssize_t>(incoming.size()));
    const std::uint32_t length =
        (static_cast<std::uint32_t>(incoming[8]) << 24)
        | (static_cast<std::uint32_t>(incoming[9]) << 16)
        | (static_cast<std::uint32_t>(incoming[10]) << 8)
        | incoming[11];
    const std::size_t oldSize = incoming.size();
    incoming.resize(oldSize + length + wms::kFrameChecksumSize);
    assert(::recv(
               socketFd,
               &incoming[oldSize],
               length + wms::kFrameChecksumSize,
               MSG_WAITALL)
           == static_cast<ssize_t>(length + wms::kFrameChecksumSize));
    ::close(socketFd);

    std::size_t consumed = 0;
    std::string error;
    return wms::decodeFrame(incoming, response, consumed, error)
        == wms::DecodeResult::Ok;
}

wms::Frame inboundRequest(int index)
{
    wms::ByteWriter payload;
    assert(payload.writeStringU8("CONCURRENT-" + std::to_string(index)));
    assert(payload.writeStringU8("User"));
    assert(payload.writeStringU8("13800138000"));
    assert(payload.writeStringU16("Address"));
    assert(payload.writeStringU8("A"));
    assert(payload.writeStringU8("A-01"));
    wms::Frame frame;
    frame.opcode = wms::OpCode::CreateInbound;
    frame.requestId = static_cast<std::uint32_t>(index + 1);
    frame.payload = payload.take();
    return frame;
}
} // namespace

int main()
{
    wms_server::ServerConfiguration configuration;
    configuration.port = static_cast<std::uint16_t>(39000 + (::getpid() % 1000));
    configuration.databasePath =
        "/tmp/express-wms-server-" + std::to_string(::getpid()) + ".db";
    configuration.idleTimeoutSeconds = 5;
    std::remove(configuration.databasePath.c_str());

    wms_server::Server server(configuration);
    std::string error;
    assert(server.initialize(error));
    std::thread serverThread([&server]() { assert(server.run() == 0); });
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    std::vector<std::thread> clients;
    for (int i = 0; i < 16; ++i) {
        clients.push_back(std::thread([&configuration, i]() {
            wms::Frame response;
            assert(transfer(configuration.port, inboundRequest(i), response));
            assert(response.flags == wms::FrameResponse);
            wms::ByteReader reader(response.payload);
            wms::Order order;
            assert(wms::decodeOrder(reader, order));
            assert(order.orderNo == "CONCURRENT-" + std::to_string(i));
        }));
    }
    for (std::size_t i = 0; i < clients.size(); ++i) {
        clients[i].join();
    }

    wms::ByteWriter listPayload;
    listPayload.writeU8(0);
    listPayload.writeU16(100);
    listPayload.writeU32(0);
    wms::Frame listRequest;
    listRequest.opcode = wms::OpCode::ListOrders;
    listRequest.requestId = 100;
    listRequest.payload = listPayload.take();
    wms::Frame listResponse;
    assert(transfer(configuration.port, listRequest, listResponse));
    wms::ByteReader listReader(listResponse.payload);
    std::uint32_t total = 0;
    std::uint16_t count = 0;
    assert(listReader.readU32(total) && listReader.readU16(count));
    assert(total == 16 && count == 16);

    server.stop();
    serverThread.join();
    std::remove(configuration.databasePath.c_str());
    std::remove((configuration.databasePath + "-shm").c_str());
    std::remove((configuration.databasePath + "-wal").c_str());
    return 0;
}
