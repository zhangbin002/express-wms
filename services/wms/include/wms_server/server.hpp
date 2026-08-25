#pragma once

#include "wms/codec.hpp"
#include "wms_server/order_repository.hpp"

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace wms_server {

struct ServerConfiguration {
    std::uint16_t port;
    std::uint32_t maxConnections;
    std::uint32_t idleTimeoutSeconds;
    std::string databasePath;

    ServerConfiguration()
        : port(9090), maxConnections(128), idleTimeoutSeconds(300),
          databasePath("data/wms.db")
    {
    }
};

class Server
{
public:
    explicit Server(const ServerConfiguration &configuration);
    ~Server();

    bool initialize(std::string &error);
    int run();
    void stop();

private:
    void serveClient(int socketFd, std::uint64_t connectionId);
    void reapFinishedThreads();
    bool readFrame(int socketFd, wms::Frame &frame);
    bool writeFrame(int socketFd, const wms::Frame &frame);
    wms::Frame handleRequest(const wms::Frame &request);

    ServerConfiguration configuration_;
    OrderRepository repository_;
    std::atomic<bool> running_;
    std::atomic<std::uint32_t> activeConnections_;
    std::atomic<std::uint64_t> nextConnectionId_;
    int listenFd_;
    std::mutex threadsMutex_;
    std::vector<std::thread> threads_;
    std::vector<std::shared_ptr<std::atomic<bool>>> threadFinished_;
    std::mutex clientsMutex_;
    std::vector<int> clientSockets_;
};

} // namespace wms_server
