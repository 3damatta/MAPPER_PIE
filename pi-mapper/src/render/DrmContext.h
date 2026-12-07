#pragma once

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <cstdint>
#include <string>

struct gbm_device;
struct gbm_surface;
struct gbm_bo;

namespace pimapper {

// Gerencia a saída direta no framebuffer/HDMI via DRM/KMS + GBM + EGL (OpenGL ES 2.0),
// sem X11 e sem Wayland, com VSync via drmModePageFlip.
class DrmContext {
public:
    DrmContext() = default;
    ~DrmContext();

    DrmContext(const DrmContext&) = delete;
    DrmContext& operator=(const DrmContext&) = delete;

    // Abre o dispositivo DRM (se devicePath vazio, detecta /dev/dri/card0 ou card1 com HDMI ativo).
    bool init(const std::string& devicePath = "");

    // Troca buffers com sincronização vertical (VSync) sem busy-wait.
    bool swapBuffers();

    void shutdown();

    int width() const noexcept { return width_; }
    int height() const noexcept { return height_; }
    int refreshHz() const noexcept { return refreshHz_; }
    EGLDisplay eglDisplay() const noexcept { return eglDisplay_; }
    EGLContext eglContext() const noexcept { return eglContext_; }

private:
    bool openDrmDevice(const std::string& preferredPath);
    bool initGbmAndEgl();
    uint32_t getOrCreateFbForBo(gbm_bo* bo);

    int drmFd_ = -1;
    uint32_t connectorId_ = 0;
    uint32_t crtcId_ = 0;
    int width_ = 0;
    int height_ = 0;
    int refreshHz_ = 60;
    bool modeSet_ = false;

    void* modeInfo_ = nullptr;   // drmModeModeInfo*
    void* savedCrtc_ = nullptr;  // drmModeCrtc*

    gbm_device* gbmDev_ = nullptr;
    gbm_surface* gbmSurf_ = nullptr;
    gbm_bo* previousBo_ = nullptr;

    EGLDisplay eglDisplay_ = EGL_NO_DISPLAY;
    EGLConfig eglConfig_ = nullptr;
    EGLContext eglContext_ = EGL_NO_CONTEXT;
    EGLSurface eglSurface_ = EGL_NO_SURFACE;
};

} // namespace pimapper
