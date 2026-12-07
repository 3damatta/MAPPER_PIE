#pragma once

#include "../core/Project.h"
#include "VideoDecoder.h"

#include <EGL/egl.h>
#include <memory>
#include <string>
#include <unordered_map>

namespace pimapper {

// Cache de vídeos com contagem real de referências:
// - Múltiplas superfícies apontando para o mesmo arquivo compartilham 1 único VideoDecoder HW.
// - Ao trocar de vídeo ou remover superfícies, decodificadores sem uso são destruídos imediatamente,
//   liberando memória CMA/GPU (corrigindo o vazamento do OMXPlayerCache original).
class MediaCache {
public:
    MediaCache() = default;
    ~MediaCache() { clear(); }

    void setEglDisplay(EGLDisplay display) noexcept { eglDisplay_ = display; }
    void setMediaDir(std::string dir) { mediaDir_ = std::move(dir); }

    // Sincroniza decodificadores ativos com as superfícies do projeto e descarta os não usados.
    void syncWithProject(const Project& project);

    // Atualiza todos os decodificadores ativos (respeitando o FPS individual de cada vídeo).
    void updateAll(double nowSec);

    // Retorna a textura GPU para uma superfície (ou textureId=0 se não houver vídeo).
    BoundTexture textureForSurface(const Surface& surface) const noexcept;

    void playAll();
    void pauseAll();
    void stopAll();
    void clear();

    size_t activeDecoders() const noexcept { return decoders_.size(); }

private:
    std::string resolvePath(const std::string& sourcePath) const;

    EGLDisplay eglDisplay_ = EGL_NO_DISPLAY;
    std::string mediaDir_ = "/var/lib/pimapper/media";
    std::unordered_map<std::string, std::unique_ptr<VideoDecoder>> decoders_;
};

} // namespace pimapper
