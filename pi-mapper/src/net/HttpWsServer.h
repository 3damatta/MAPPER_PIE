#pragma once

#include "Protocol.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace pimapper {

struct ServerConfig {
    std::string bindIp = "192.168.4.1"; // Restrito à interface do hotspot por padrão
    int port = 8080;
    std::string mediaDir = "/var/lib/pimapper/media";
    std::string projectsDir = "/var/lib/pimapper/projects";
    std::string authFile = "/etc/pimapper/auth.json";
    uint64_t maxUploadBytes = 1024ULL * 1024ULL * 1024ULL; // 1 GB limite padrão
};

struct SystemTelemetry {
    double cpuPercent = 0.0;
    double tempCelsius = 0.0;
    uint64_t freeDiskBytes = 0;
    uint64_t ramUsedMb = 0;
    double fpsCurrent = 0.0;
    std::string activeVideo;
};

// Servidor HTTP REST + WebSocket leve (POSIX sockets, zero dependências externas)
// executado em thread dedicada dentro do próprio processo do player.
class HttpWsServer {
public:
    using TelemetryProvider = std::function<SystemTelemetry()>;

    HttpWsServer(ServerConfig cfg,
                 AuthStore& auth,
                 ProtocolHandler& protocol,
                 TelemetryProvider telemetry);
    ~HttpWsServer();

    bool start();
    void stop();

private:
    void acceptLoop();
    void handleClient(int fd);
    void handleHttp(int fd,
                    const std::string& method,
                    const std::string& target,
                    const std::string& headersRaw,
                    const std::string& initialBody);
    void handleWebSocket(int fd, const std::string& wsKey);

    bool checkAuth(const std::string& headersRaw, const std::string& query) const;
    void sendHttpResponse(int fd, int status, const char* statusText,
                          const char* contentType, const std::string& body,
                          const std::string& origin = "") const;
    void handleVideoUpload(int fd,
                           const std::string& filename,
                           const std::string& headersRaw,
                           const std::string& initialBody,
                           const std::string& origin);
    std::string buildStatusJson() const;
    std::string listDirJson(const std::string& dirPath) const;

    ServerConfig cfg_;
    AuthStore& auth_;
    ProtocolHandler& protocol_;
    TelemetryProvider telemetry_;

    int listenFd_ = -1;
    std::atomic<bool> running_{false};
    std::thread serverThread_;
};

} // namespace pimapper
