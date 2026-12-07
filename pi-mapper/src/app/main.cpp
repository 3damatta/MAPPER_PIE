#include "PlayerApp.h"

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {
pimapper::PlayerApp* gApp = nullptr;

void handleSignal(int /*sig*/) {
    if (gApp) {
        gApp->requestStop();
    }
}

void printUsage(const char* argv0) {
    std::fprintf(stdout,
                 "PiMapper Headless Player + Servidor REST/WS (GLES 2.0 + DRM/KMS + V4L2 M2M HW)\n"
                 "Uso: %s [opcoes]\n"
                 "  --project <arquivo>         Projeto .json ou surfaces.xml legado\n"
                 "  --media-dir <diretorio>     Diretorio base de videos (padrao: /var/lib/pimapper/media)\n"
                 "  --projects-dir <diretorio>  Diretorio de projetos (padrao: /var/lib/pimapper/projects)\n"
                 "  --drm-device <caminho>      Dispositivo DRM (ex.: /dev/dri/card0)\n"
                 "  --bind-ip <ip>              IP de bind do servidor (padrao: 192.168.4.1)\n"
                 "  --port <porta>              Porta HTTP/WS (padrao: 8080)\n"
                 "  --token-file <arquivo>      Arquivo com token de pareamento (padrao: /etc/pimapper/token)\n"
                 "  --no-server                 Desabilita servidor HTTP/WS\n"
                 "  --test-pattern <grid|bars>  Inicia em modo padrao de teste\n"
                 "  --benchmark <segundos>      Roda por N segundos e imprime metricas de FPS\n"
                 "  --help                      Exibe esta ajuda\n",
                 argv0);
}
} // namespace

int main(int argc, char** argv) {
    pimapper::PlayerConfig cfg;

    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--project") == 0 && i + 1 < argc) {
            cfg.projectPath = argv[++i];
        } else if (std::strcmp(argv[i], "--media-dir") == 0 && i + 1 < argc) {
            cfg.mediaDir = argv[++i];
        } else if (std::strcmp(argv[i], "--projects-dir") == 0 && i + 1 < argc) {
            cfg.projectsDir = argv[++i];
        } else if (std::strcmp(argv[i], "--drm-device") == 0 && i + 1 < argc) {
            cfg.drmDevice = argv[++i];
        } else if (std::strcmp(argv[i], "--bind-ip") == 0 && i + 1 < argc) {
            cfg.bindIp = argv[++i];
        } else if (std::strcmp(argv[i], "--port") == 0 && i + 1 < argc) {
            cfg.httpPort = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--token-file") == 0 && i + 1 < argc) {
            cfg.tokenFile = argv[++i];
        } else if (std::strcmp(argv[i], "--no-server") == 0) {
            cfg.enableServer = false;
        } else if (std::strcmp(argv[i], "--test-pattern") == 0 && i + 1 < argc) {
            const char* mode = argv[++i];
            if (std::strcmp(mode, "grid") == 0) cfg.initialTestPattern = pimapper::TestPatternMode::Grid;
            else if (std::strcmp(mode, "bars") == 0) cfg.initialTestPattern = pimapper::TestPatternMode::ColorBars;
        } else if (std::strcmp(argv[i], "--benchmark") == 0 && i + 1 < argc) {
            cfg.benchmarkSeconds = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--help") == 0 || std::strcmp(argv[i], "-h") == 0) {
            printUsage(argv[0]);
            return 0;
        }
    }

    pimapper::PlayerApp app;
    gApp = &app;
    std::signal(SIGINT, handleSignal);
    std::signal(SIGTERM, handleSignal);

    if (!app.init(cfg)) {
        std::fprintf(stderr, "[ERRO] Falha ao inicializar PiMapper Player\n");
        return 1;
    }

    const int rc = app.run();
    app.shutdown();
    gApp = nullptr;
    return rc;
}
