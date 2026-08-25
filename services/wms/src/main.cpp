#include "wms_server/server.hpp"

#include <csignal>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <limits.h>
#include <map>
#include <sstream>
#include <string>
#include <sys/stat.h>

namespace {
wms_server::Server *gServer = 0;

void handleSignal(int)
{
    if (gServer) {
        gServer->stop();
    }
}

std::string trim(const std::string &value)
{
    const std::string whitespace = " \t\r\n";
    const std::size_t first = value.find_first_not_of(whitespace);
    if (first == std::string::npos) {
        return std::string();
    }
    const std::size_t last = value.find_last_not_of(whitespace);
    return value.substr(first, last - first + 1);
}

std::map<std::string, std::string> loadEnvironment(const std::string &path)
{
    std::map<std::string, std::string> values;
    std::ifstream input(path.c_str());
    std::string line;
    while (std::getline(input, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#') {
            continue;
        }
        const std::size_t equals = line.find('=');
        if (equals == std::string::npos) {
            continue;
        }
        values[trim(line.substr(0, equals))] = trim(line.substr(equals + 1));
    }
    return values;
}

std::string defaultEnvironmentPath(const char *executable)
{
    char resolved[PATH_MAX];
    const char *path = ::realpath(executable, resolved);
    const std::string executablePath = path ? path : executable;
    const std::size_t slash = executablePath.find_last_of('/');
    const std::string directory =
        slash == std::string::npos ? "." : executablePath.substr(0, slash);
    return directory + "/.env";
}

std::string value(
    const std::map<std::string, std::string> &fileValues,
    const char *name,
    const std::string &fallback)
{
    const char *environment = std::getenv(name);
    if (environment && *environment) {
        return environment;
    }
    const std::map<std::string, std::string>::const_iterator found =
        fileValues.find(name);
    return found == fileValues.end() ? fallback : found->second;
}

std::uint32_t unsignedValue(
    const std::map<std::string, std::string> &fileValues,
    const char *name,
    std::uint32_t fallback)
{
    std::istringstream input(value(fileValues, name, ""));
    std::uint32_t parsed = 0;
    return (input >> parsed) ? parsed : fallback;
}

void ensureDatabaseDirectory(const std::string &databasePath)
{
    const std::size_t slash = databasePath.find_last_of('/');
    if (slash != std::string::npos && slash > 0) {
        const std::string directory = databasePath.substr(0, slash);
        ::mkdir(directory.c_str(), 0755);
    }
}
} // namespace

int main(int argc, char **argv)
{
    std::string environmentFile = defaultEnvironmentPath(argv[0]);
    for (int i = 1; i + 1 < argc; ++i) {
        if (std::string(argv[i]) == "--env") {
            environmentFile = argv[++i];
        }
    }
    const std::map<std::string, std::string> values =
        loadEnvironment(environmentFile);

    wms_server::ServerConfiguration configuration;
    configuration.port = static_cast<std::uint16_t>(
        unsignedValue(values, "WMS_PORT", configuration.port));
    configuration.maxConnections =
        unsignedValue(values, "WMS_MAX_CONNECTIONS", configuration.maxConnections);
    configuration.idleTimeoutSeconds = unsignedValue(
        values, "WMS_IDLE_TIMEOUT_SEC", configuration.idleTimeoutSeconds);
    configuration.databasePath =
        value(values, "WMS_DB_PATH", configuration.databasePath);
    ensureDatabaseDirectory(configuration.databasePath);

    wms_server::Server server(configuration);
    std::string error;
    if (!server.initialize(error)) {
        std::cerr << "database initialization failed: " << error << '\n';
        return 1;
    }

    gServer = &server;
    std::signal(SIGINT, handleSignal);
    std::signal(SIGTERM, handleSignal);
    std::signal(SIGPIPE, SIG_IGN);
    const int result = server.run();
    gServer = 0;
    return result;
}
