#pragma once

#include "../core/Project.h"
#include "../render/DrmContext.h"
#include "../render/GlRenderer.h"
#include "../video/MediaCache.h"

#include <atomic>
#include <cstdint>
#include <string>

namespace pimapper {

struct PlayerConfig {
    std::string projectPath = "/var/lib/pimapper/projects/default.json";
    std::string mediaDir = "/var/lib/pimapper/media";
    std::string drmDevice;
    TestPatternMode initialTestPattern = TestPatternMode::Off;
    int benchmarkSeconds = 0; // > 0 encerra automaticamente após N segundos imprimindo relatório de FPS
};

struct RuntimeStats {
    double fpsCurrent = 0.0;
    double fpsMin = 999.0;
    uint64_t totalFrames = 0;
    uint64_t droppedFrames = 0;
};

// Aplicação principal headless (sem GUI local, sem mouse/teclado).
// Projeta diretamente via DRM/KMS + GLES 2.0 + V4L2 M2M DMA-BUF.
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

    PlayerConfig config_{};
    Project project_{};
    DrmContext drm_{};
    GlRenderer renderer_{};
    MediaCache media_{};
    RuntimeStats stats_{};
    std::atomic<bool> running_{false};
};

} // namespace pimapper
