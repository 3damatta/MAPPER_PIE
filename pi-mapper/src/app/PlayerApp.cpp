#include "PlayerApp.h"

#include <chrono>
#include <cstdio>
#include <fstream>
#include <random>

namespace pimapper {

double PlayerApp::monotonicSeconds() noexcept {
    using clock = std::chrono::steady_clock;
    const auto now = clock::now().time_since_epoch();
    return std::chrono::duration<double>(now).count();
}

std::string PlayerApp::loadOrGenerateToken(const std::string& path) {
    {
        std::ifstream in(path);
        std::string tok;
        if (in && std::getline(in, tok) && tok.size() >= 16) {
            while (!tok.empty() && (tok.back() == '\r' || tok.back() == '\n' || tok.back() == ' ')) {
                tok.pop_back();
            }
            return tok;
        }
    }
    static constexpr char kChars[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    std::random_device rd;
    std::string tok;
    tok.reserve(32);
    for (int i = 0; i < 32; ++i) {
        tok += kChars[rd() % (sizeof(kChars) - 1)];
    }
    std::ofstream out(path, std::ios::trunc);
    if (out) out << tok << "\n";
    return tok;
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

    if (config_.enableServer) {
        auth_.setPairingToken(loadOrGenerateToken(config_.tokenFile));

        ProtocolHandler::Callbacks cb;
        cb.onProjectMutated = [this]() {
            mediaSyncNeeded_.store(true, std::memory_order_release);
        };
        cb.onPlayback = [this](PlaybackAction act) {
            pendingPlaybackAction_.store(static_cast<int>(act), std::memory_order_release);
        };
        cb.onProjectSave = [this](const std::string& name) {
            const std::string target = config_.projectsDir + "/" + name + ".json";
            return project_.saveToFile(target);
        };
        cb.onProjectLoad = [this](const std::string& name) {
            const std::string target = config_.projectsDir + "/" + name + ".json";
            Project loaded;
            if (!Project::loadFromFile(target, loaded)) return false;
            project_ = std::move(loaded);
            mediaSyncNeeded_.store(true, std::memory_order_release);
            return true;
        };

        protocol_ = std::make_unique<ProtocolHandler>(project_, projectMutex_, std::move(cb));

        ServerConfig scfg;
        scfg.bindIp = config_.bindIp;
        scfg.port = config_.httpPort;
        scfg.mediaDir = config_.mediaDir;
        scfg.projectsDir = config_.projectsDir;

        server_ = std::make_unique<HttpWsServer>(scfg, auth_, *protocol_, [this]() {
            SystemTelemetry t;
            t.fpsCurrent = stats_.fpsCurrent;
            std::lock_guard<std::mutex> lk(projectMutex_);
            for (const auto& s : project_.surfaces) {
                if (!s.sourcePath.empty()) {
                    t.activeVideo = s.sourcePath;
                    break;
                }
            }
            return t;
        });
        if (!server_->start()) {
            std::fprintf(stderr, "[APP] Aviso: falha ao subir servidor HTTP/WS em %s:%d\n",
                         scfg.bindIp.c_str(), scfg.port);
        }
    }

    return true;
}

int PlayerApp::run() {
    running_.store(true);

    const double startTime = monotonicSeconds();
    double lastFrameTime = startTime;
    double windowStart = startTime;
    uint64_t windowFrames = 0;

    const double expectedFrameSec = 1.0 / static_cast<double>(drm_.refreshHz() > 0 ? drm_.refreshHz() : 60);
    const double dropThresholdSec = expectedFrameSec * 1.6;

    while (running_.load(std::memory_order_relaxed)) {
        const double now = monotonicSeconds();
        const double dt = now - lastFrameTime;
        lastFrameTime = now;

        if (stats_.totalFrames > 5 && dt > dropThresholdSec) {
            ++stats_.droppedFrames;
        }

        // Aplica comandos assíncronos vindos do WebSocket na thread de render (dona do contexto EGL)
        const int pbAct = pendingPlaybackAction_.exchange(-1, std::memory_order_acq_rel);
        if (pbAct >= 0) {
            const auto act = static_cast<PlaybackAction>(pbAct);
            if (act == PlaybackAction::Play) media_.playAll();
            else if (act == PlaybackAction::Pause) media_.pauseAll();
            else if (act == PlaybackAction::Stop) media_.stopAll();
        }

        if (mediaSyncNeeded_.exchange(false, std::memory_order_acq_rel)) {
            std::lock_guard<std::mutex> lk(projectMutex_);
            media_.syncWithProject(project_);
            renderer_.pruneUnusedMeshes(project_);
        }

        media_.updateAll(now);

        {
            std::lock_guard<std::mutex> lk(projectMutex_);
            renderer_.beginFrame(project_.canvasWidth, project_.canvasHeight);

            if (project_.testPattern != TestPatternMode::Off) {
                renderer_.drawFullscreenTestPattern(project_.testPattern);
            } else {
                for (auto& surface : project_.surfaces) {
                    const BoundTexture tex = media_.textureForSurface(surface);
                    renderer_.drawSurface(surface, tex);
                }
            }
        }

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
    if (server_) {
        server_->stop();
        server_.reset();
    }
    media_.clear();
    renderer_.shutdown();
    drm_.shutdown();
}

} // namespace pimapper
