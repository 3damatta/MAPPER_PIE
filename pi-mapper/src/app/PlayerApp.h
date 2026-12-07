#pragma once

#include "../core/Project.h"
#include "../net/HttpWsServer.h"
#include "../net/Protocol.h"
#include "../render/DrmContext.h"
#include "../render/GlRenderer.h"
#include "../video/MediaCache.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>

namespace pimapper {

struct PlayerConfig {
    std::string projectPath = "/var/lib/pimapper/projects/default.json";
    std::string projectsDir = "/var/lib/pimapper/projects";
    std::string mediaDir = "/var/lib/pimapper/media";
    std::string drmDevice;
    std::string bindIp = "192.168.4.1";
    int httpPort = 8080;
    std::string tokenFile = "/etc/pimapper/token";
    TestPatternMode initialTestPattern = TestPatternMode::Off;
    int benchmarkSeconds = 0; // > 0 encerra automaticamente após N segundos imprimindo relatório de FPS
    bool enableServer = true;
};

struct RuntimeStats {
    double fpsCurrent = 0.0;
    double fpsMin = 999.0;
    uint64_t totalFrames = 0;
    uint64_t droppedFrames = 0;
};

// Aplicação principal headless (sem GUI local, sem mouse/teclado).
// Projeta diretamente via DRM/KMS + GLES 2.0 + V4L2 M2M DMA-BUF e expõe API REST + WebSocket.
class PlayerApp {
public:
    PlayerApp() = default;
    ~PlayerApp() { shutdown(); }

    bool init(const PlayerConfig& config);
    int run();
    void requestStop() noexcept { running_.store(false); }
    void shutdown();

    const RuntimeStats& stats() const noexcept { return stats_; }

private:
    static double monotonicSeconds() noexcept;
    std::string loadOrGenerateToken(const std::string& path);

    PlayerConfig config_{};
    Project project_{};
    std::mutex projectMutex_;
    std::atomic<bool> mediaSyncNeeded_{false};
    std::atomic<int> pendingPlaybackAction_{-1};

    DrmContext drm_{};
    GlRenderer renderer_{};
    MediaCache media_{};
    AuthStore auth_{};
    std::unique_ptr<ProtocolHandler> protocol_;
    std::unique_ptr<HttpWsServer> server_;

    RuntimeStats stats_{};
    std::atomic<bool> running_{false};
};

} // namespace pimapper
