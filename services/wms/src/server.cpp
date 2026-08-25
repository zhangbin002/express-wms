#include "wms_server/server.hpp"

#include "wms/codec.hpp"

#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <iostream>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>

namespace wms_server {
namespace {

bool readExact(int socketFd, std::uint8_t *data, std::size_t size)
{
    std::size_t offset = 0;
    while (offset < size) {
        const ssize_t received =
            ::recv(socketFd, data + offset, size - offset, 0);
        if (received == 0) {
            return false;
        }
        if (received < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        offset += static_cast<std::size_t>(received);
    }
    return true;
}

bool writeAll(int socketFd, const std::uint8_t *data, std::size_t size)
{
    std::size_t offset = 0;
    while (offset < size) {
#if defined(__linux__)
        const ssize_t sent =
            ::send(socketFd, data + offset, size - offset, MSG_NOSIGNAL);
#else
        const ssize_t sent = ::send(socketFd, data + offset, size - offset, 0);
#endif
        if (sent < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        if (sent == 0) {
            return false;
        }
        offset += static_cast<std::size_t>(sent);
    }
    return true;
}

std::uint32_t readU32(const std::uint8_t *data)
{
    return (static_cast<std::uint32_t>(data[0]) << 24)
        | (static_cast<std::uint32_t>(data[1]) << 16)
        | (static_cast<std::uint32_t>(data[2]) << 8)
        | static_cast<std::uint32_t>(data[3]);
}

wms::Frame errorFrame(
    const wms::Frame &request,
    wms::ErrorCode code,
    const std::string &message)
{
    wms::ErrorPayload error;
    error.code = code;
    error.message = message;
    wms::ByteWriter writer;
    wms::encodeError(error, writer);

    wms::Frame response;
    response.flags = wms::FrameResponse | wms::FrameError;
    response.opcode = request.opcode;
    response.requestId = request.requestId;
    response.payload = writer.take();
    return response;
}

wms::Frame successFrame(const wms::Frame &request, wms::ByteWriter &writer)
{
    wms::Frame response;
    response.flags = wms::FrameResponse;
    response.opcode = request.opcode;
    response.requestId = request.requestId;
    response.payload = writer.take();
    return response;
}

wms::Frame repositoryFrame(
    const wms::Frame &request,
    const RepositoryResult &result)
{
    if (!result.ok()) {
        return errorFrame(request, result.code, result.message);
    }
    wms::ByteWriter writer;
    if (!wms::encodeOrder(result.order, writer)) {
        return errorFrame(
            request, wms::ErrorCode::InternalError, "cannot encode order");
    }
    return successFrame(request, writer);
}

bool readOrderFields(wms::ByteReader &reader, wms::Order &order)
{
    return reader.readStringU8(order.orderNo)
        && reader.readStringU8(order.recipientName)
        && reader.readStringU8(order.phone)
        && reader.readStringU16(order.address)
        && reader.readStringU8(order.shelfPrimary)
        && reader.readStringU8(order.shelfSecondary)
        && reader.remaining() == 0;
}

} // namespace

Server::Server(const ServerConfiguration &configuration)
    : configuration_(configuration),
      repository_(configuration.databasePath),
      running_(false),
      activeConnections_(0),
      nextConnectionId_(1),
      listenFd_(-1)
{
}

Server::~Server()
{
    stop();
    std::lock_guard<std::mutex> lock(threadsMutex_);
    for (std::size_t i = 0; i < threads_.size(); ++i) {
        if (threads_[i].joinable()) {
            threads_[i].join();
        }
    }
    threads_.clear();
    threadFinished_.clear();
}

bool Server::initialize(std::string &error)
{
    return repository_.initialize(error);
}

int Server::run()
{
    listenFd_ = ::socket(AF_INET, SOCK_STREAM, 0);
    if (listenFd_ < 0) {
        std::cerr << "socket failed: " << std::strerror(errno) << '\n';
        return 1;
    }
    int reuse = 1;
    ::setsockopt(listenFd_, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));

    sockaddr_in address;
    std::memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_port = htons(configuration_.port);
    if (::bind(
            listenFd_,
            reinterpret_cast<sockaddr *>(&address),
            sizeof(address))
        != 0) {
        std::cerr << "bind failed: " << std::strerror(errno) << '\n';
        return 1;
    }
    if (::listen(listenFd_, 128) != 0) {
        std::cerr << "listen failed: " << std::strerror(errno) << '\n';
        return 1;
    }

    running_ = true;
    std::cout << "WMS server listening on 0.0.0.0:" << configuration_.port
              << ", database=" << configuration_.databasePath << '\n';
    while (running_) {
        const int client = ::accept(listenFd_, 0, 0);
        if (client < 0) {
            if (errno == EINTR) {
                continue;
            }
            if (running_) {
                std::cerr << "accept failed: " << std::strerror(errno) << '\n';
            }
            break;
        }
        if (activeConnections_ >= configuration_.maxConnections) {
            ::close(client);
            continue;
        }
        reapFinishedThreads();

#if defined(__APPLE__)
        int noSigPipe = 1;
        ::setsockopt(
            client, SOL_SOCKET, SO_NOSIGPIPE, &noSigPipe, sizeof(noSigPipe));
#endif
        timeval timeout;
        timeout.tv_sec = configuration_.idleTimeoutSeconds;
        timeout.tv_usec = 0;
        ::setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
        ::setsockopt(client, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));

        {
            std::lock_guard<std::mutex> lock(clientsMutex_);
            clientSockets_.push_back(client);
        }
        ++activeConnections_;
        const std::uint64_t connectionId = nextConnectionId_++;
        const std::shared_ptr<std::atomic<bool>> finished(
            new std::atomic<bool>(false));
        std::lock_guard<std::mutex> lock(threadsMutex_);
        threads_.push_back(std::thread([this, client, connectionId, finished]() {
            serveClient(client, connectionId);
            finished->store(true);
        }));
        threadFinished_.push_back(finished);
    }
    return 0;
}

void Server::reapFinishedThreads()
{
    std::lock_guard<std::mutex> lock(threadsMutex_);
    for (std::size_t i = threads_.size(); i > 0; --i) {
        const std::size_t index = i - 1;
        if (!threadFinished_[index]->load()) {
            continue;
        }
        if (threads_[index].joinable()) {
            threads_[index].join();
        }
        threads_.erase(threads_.begin() + static_cast<std::ptrdiff_t>(index));
        threadFinished_.erase(
            threadFinished_.begin() + static_cast<std::ptrdiff_t>(index));
    }
}

void Server::stop()
{
    if (!running_.exchange(false)) {
        return;
    }
    if (listenFd_ >= 0) {
        ::shutdown(listenFd_, SHUT_RDWR);
        ::close(listenFd_);
        listenFd_ = -1;
    }
    std::lock_guard<std::mutex> lock(clientsMutex_);
    for (std::size_t i = 0; i < clientSockets_.size(); ++i) {
        ::shutdown(clientSockets_[i], SHUT_RDWR);
    }
}

void Server::serveClient(int socketFd, std::uint64_t connectionId)
{
    std::cout << "client connected id=" << connectionId << '\n';
    wms::Frame request;
    while (running_ && readFrame(socketFd, request)) {
        const std::chrono::steady_clock::time_point started =
            std::chrono::steady_clock::now();
        const wms::Frame response = handleRequest(request);
        const long long elapsedMs =
            std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - started)
                .count();
        std::cout << "request connection=" << connectionId
                  << " id=" << request.requestId
                  << " opcode=" << static_cast<int>(request.opcode)
                  << " error=" << ((response.flags & wms::FrameError) ? 1 : 0)
                  << " elapsed_ms=" << elapsedMs << '\n';
        if (!writeFrame(socketFd, response)) {
            break;
        }
    }
    ::close(socketFd);
    {
        std::lock_guard<std::mutex> lock(clientsMutex_);
        clientSockets_.erase(
            std::remove(clientSockets_.begin(), clientSockets_.end(), socketFd),
            clientSockets_.end());
    }
    --activeConnections_;
    std::cout << "client disconnected id=" << connectionId << '\n';
}

bool Server::readFrame(int socketFd, wms::Frame &frame)
{
    std::vector<std::uint8_t> bytes(wms::kFrameHeaderSize);
    if (!readExact(socketFd, &bytes[0], bytes.size())) {
        return false;
    }
    const std::uint32_t payloadLength = readU32(&bytes[8]);
    if (payloadLength > wms::kMaxPayloadSize) {
        return false;
    }
    const std::size_t remaining = payloadLength + wms::kFrameChecksumSize;
    const std::size_t original = bytes.size();
    bytes.resize(original + remaining);
    if (!readExact(socketFd, &bytes[original], remaining)) {
        return false;
    }
    std::size_t consumed = 0;
    std::string error;
    return wms::decodeFrame(bytes, frame, consumed, error) == wms::DecodeResult::Ok;
}

bool Server::writeFrame(int socketFd, const wms::Frame &frame)
{
    const std::vector<std::uint8_t> bytes = wms::encodeFrame(frame);
    return !bytes.empty() && writeAll(socketFd, &bytes[0], bytes.size());
}

wms::Frame Server::handleRequest(const wms::Frame &request)
{
    if (request.flags != 0) {
        return errorFrame(
            request, wms::ErrorCode::ProtocolError, "request flags must be zero");
    }
    wms::ByteReader reader(request.payload);
    switch (request.opcode) {
    case wms::OpCode::Ping: {
        if (reader.remaining() != 0) {
            return errorFrame(
                request, wms::ErrorCode::InvalidArgument, "PING payload must be empty");
        }
        wms::ByteWriter writer;
        return successFrame(request, writer);
    }
    case wms::OpCode::CreateInbound: {
        wms::Order order;
        if (!readOrderFields(reader, order)) {
            return errorFrame(
                request, wms::ErrorCode::InvalidArgument, "invalid inbound payload");
        }
        return repositoryFrame(request, repository_.createInbound(order));
    }
    case wms::OpCode::GetOrder: {
        std::string orderNo;
        if (!reader.readStringU8(orderNo) || reader.remaining() != 0) {
            return errorFrame(
                request, wms::ErrorCode::InvalidArgument, "invalid get payload");
        }
        return repositoryFrame(request, repository_.getOrder(orderNo, false));
    }
    case wms::OpCode::ListOrders: {
        std::uint8_t statusMask = 0;
        std::uint16_t limit = 0;
        std::uint32_t offset = 0;
        if (!reader.readU8(statusMask) || !reader.readU16(limit)
            || !reader.readU32(offset) || reader.remaining() != 0) {
            return errorFrame(
                request, wms::ErrorCode::InvalidArgument, "invalid list payload");
        }
        const RepositoryResult result =
            repository_.listOrders(statusMask, limit, offset);
        if (!result.ok()) {
            return errorFrame(request, result.code, result.message);
        }
        wms::ByteWriter writer;
        writer.writeU32(result.total);
        writer.writeU16(static_cast<std::uint16_t>(result.orders.size()));
        for (std::size_t i = 0; i < result.orders.size(); ++i) {
            if (!wms::encodeOrder(result.orders[i], writer)) {
                return errorFrame(
                    request, wms::ErrorCode::InternalError, "cannot encode order list");
            }
        }
        return successFrame(request, writer);
    }
    case wms::OpCode::UpdateOrder: {
        std::string orderNo;
        std::uint32_t version = 0;
        std::uint8_t mask = 0;
        wms::Order values;
        if (!reader.readStringU8(orderNo) || !reader.readU32(version)
            || !reader.readU8(mask)) {
            return errorFrame(
                request, wms::ErrorCode::InvalidArgument, "invalid update payload");
        }
        if ((mask & wms::UpdateRecipientName)
            && !reader.readStringU8(values.recipientName)) {
            return errorFrame(request, wms::ErrorCode::InvalidArgument, "invalid name");
        }
        if ((mask & wms::UpdatePhone) && !reader.readStringU8(values.phone)) {
            return errorFrame(request, wms::ErrorCode::InvalidArgument, "invalid phone");
        }
        if ((mask & wms::UpdateAddress) && !reader.readStringU16(values.address)) {
            return errorFrame(request, wms::ErrorCode::InvalidArgument, "invalid address");
        }
        if ((mask & wms::UpdateShelfPrimary)
            && !reader.readStringU8(values.shelfPrimary)) {
            return errorFrame(
                request, wms::ErrorCode::InvalidArgument, "invalid primary shelf");
        }
        if ((mask & wms::UpdateShelfSecondary)
            && !reader.readStringU8(values.shelfSecondary)) {
            return errorFrame(
                request, wms::ErrorCode::InvalidArgument, "invalid secondary shelf");
        }
        if (reader.remaining() != 0) {
            return errorFrame(
                request, wms::ErrorCode::InvalidArgument, "trailing update bytes");
        }
        return repositoryFrame(
            request, repository_.updateOrder(orderNo, version, mask, values));
    }
    case wms::OpCode::MarkOutbound:
    case wms::OpCode::DeleteOrder: {
        std::string orderNo;
        std::uint32_t version = 0;
        if (!reader.readStringU8(orderNo) || !reader.readU32(version)
            || reader.remaining() != 0) {
            return errorFrame(
                request, wms::ErrorCode::InvalidArgument, "invalid state payload");
        }
        const RepositoryResult result =
            request.opcode == wms::OpCode::MarkOutbound
            ? repository_.markOutbound(orderNo, version)
            : repository_.deleteOrder(orderNo, version);
        return repositoryFrame(request, result);
    }
    }
    return errorFrame(
        request, wms::ErrorCode::ProtocolError, "unknown opcode");
}

} // namespace wms_server
