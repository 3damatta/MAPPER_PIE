#include "PlayerApp.h"

#include <chrono>
#include <cstdio>

namespace pimapper {

double PlayerApp::monotonicSeconds() noexcept {
    using clock = std::chrono::steady_clock;
    const auto now = clock::now().time_since_epoch();
    return std::chrono::duration<double>(now).count();
}

bool PlayerApp::init(const PlayerConfig& config) {
    config_ = config;

    if (!drm_.init(config_.drmDevice)) {
        return false;
    }

    if (!renderer_.init(drm_.width(), drm_.height())) {
        drm_.shutdown();
        return false;
    }

    media_.setEglDisplay(drm_.eglDisplay());
    media_.setMediaDir(config_.mediaDir);

    std::string err;
    if (!config_.projectPath.empty() && Project::loadFromFile(config_.projectPath, project_, &err)) {
        std::fprintf(stderr, "[APP] Projeto carregado: %s (%zu superficies)\n",
                     config_.projectPath.c_str(), project_.surfaces.size());
    } else {
        // Projeto padrão com 1 superfície Quad preenchendo a tela para feedback imediato
        project_.name = "default";
        project_.canvasWidth = drm_.width();
        project_.canvasHeight = drm_.height();
        project_.surfaces.clear();
        Surface s = Surface::createDefault("quad_1", SurfaceType::Quad,
                                           static_cast<float>(project_.canvasWidth),
                                           static_cast<float>(project_.canvasHeight));
        project_.surfaces.push_back(std::move(s));
        std::fprintf(stderr, "[APP] Usando projeto padrao (%s)\n", err.c_str());
    }

    if (config_.initialTestPattern != TestPatternMode::Off) {
        project_.testPattern = config_.initialTestPattern;
    }

    media_.syncWithProject(project_);
    return true;
}

int PlayerApp::run() {
    running_.store(true);

    const double startTime = monotonicSeconds();
    double lastFrameTime = startTime;
    double windowStart = startTime;
    uint64_t windowFrames = 0;

    // Limiar para considerar queda de frame (1,5x o período do monitor)
    const double expectedFrameSec = 1.0 / static_cast<double>(drm_.refreshHz() > 0 ? drm_.refreshHz() : 60);
    const double dropThresholdSec = expectedFrameSec * 1.6;

    while (running_.load(std::memory_order_relaxed)) {
        const double now = monotonicSeconds();
        const double dt = now - lastFrameTime;
        lastFrameTime = now;

        if (stats_.totalFrames > 5 && dt > dropThresholdSec) {
            ++stats_.droppedFrames;
        }

        // 1. Atualiza decodificadores HW (somente quando há frame devido pelo FPS do vídeo)
        media_.updateAll(now);

        // 2. Renderiza no framebuffer GLES 2.0
        renderer_.beginFrame(project_.canvasWidth, project_.canvasHeight);

        if (project_.testPattern != TestPatternMode::Off) {
            renderer_.drawFullscreenTestPattern(project_.testPattern);
        } else {
            for (auto& surface : project_.surfaces) {
                const BoundTexture tex = media_.textureForSurface(surface);
                renderer_.drawSurface(surface, tex);
            }
        }

        // 3. Page flip sincronizado com VSync via DRM/KMS
        if (!drm_.swapBuffers()) {
            std::fprintf(stderr, "[APP] Falha em swapBuffers, encerrando\n");
            return 1;
        }

        ++stats_.totalFrames;
        ++windowFrames;

        if (now - windowStart >= 1.0) {
            stats_.fpsCurrent = static_cast<double>(windowFrames) / (now - windowStart);
            if (stats_.fpsCurrent < stats_.fpsMin) {
                stats_.fpsMin = stats_.fpsCurrent;
            }
            windowFrames = 0;
            windowStart = now;
        }

        if (config_.benchmarkSeconds > 0 && (now - startTime) >= static_cast<double>(config_.benchmarkSeconds)) {
            const double elapsed = now - startTime;
            const double fpsAvg = static_cast<double>(stats_.totalFrames) / elapsed;
            std::fprintf(stdout,
                         "BENCHMARK_RESULT duration_s=%.2f frames=%llu fps_avg=%.2f fps_min=%.2f dropped=%llu decoders=%zu\n",
                         elapsed,
                         static_cast<unsigned long long>(stats_.totalFrames),
                         fpsAvg,
                         stats_.fpsMin < 999.0 ? stats_.fpsMin : fpsAvg,
                         static_cast<unsigned long long>(stats_.droppedFrames),
                         media_.activeDecoders());
            break;
        }
    }

    return 0;
}

void PlayerApp::shutdown() {
    media_.clear();
    renderer_.shutdown();
    drm_.shutdown();
}

} // namespace pimapper
