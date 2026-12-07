#include "DrmContext.h"

#include <GLES2/gl2.h>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <gbm.h>
#include <poll.h>
#include <unistd.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

namespace pimapper {

namespace {

struct DrmFb {
    int drmFd = -1;
    uint32_t fbId = 0;
};

void fbDestroyCallback(gbm_bo* /*bo*/, void* data) {
    auto* fb = static_cast<DrmFb*>(data);
    if (fb) {
        if (fb->fbId != 0 && fb->drmFd >= 0) {
            drmModeRmFB(fb->drmFd, fb->fbId);
        }
        delete fb;
    }
}

void pageFlipHandler(int /*fd*/,
                     unsigned int /*frame*/,
                     unsigned int /*sec*/,
                     unsigned int /*usec*/,
                     void* data) {
    auto* waiting = static_cast<bool*>(data);
    *waiting = false;
}

} // namespace

DrmContext::~DrmContext() {
    shutdown();
}

bool DrmContext::init(const std::string& devicePath) {
    if (!openDrmDevice(devicePath)) {
        return false;
    }
    if (!initGbmAndEgl()) {
        shutdown();
        return false;
    }
    return true;
}

bool DrmContext::openDrmDevice(const std::string& preferredPath) {
    const char* candidates[3] = {
        preferredPath.empty() ? nullptr : preferredPath.c_str(),
        "/dev/dri/card1",
        "/dev/dri/card0"
    };

    for (const char* path : candidates) {
        if (!path) continue;
        int fd = ::open(path, O_RDWR | O_CLOEXEC);
        if (fd < 0) continue;

        drmModeRes* res = drmModeGetResources(fd);
        if (!res) {
            ::close(fd);
            continue;
        }

        drmModeConnector* conn = nullptr;
        for (int i = 0; i < res->count_connectors; ++i) {
            drmModeConnector* c = drmModeGetConnector(fd, res->connectors[i]);
            if (c && c->connection == DRM_MODE_CONNECTED && c->count_modes > 0) {
                conn = c;
                break;
            }
            if (c) drmModeFreeConnector(c);
        }

        if (!conn) {
            drmModeFreeResources(res);
            ::close(fd);
            continue;
        }

        // Seleciona modo preferido (ou primeiro disponível, priorizando 1080p/720p)
        auto* chosenMode = new drmModeModeInfo(conn->modes[0]);
        for (int i = 0; i < conn->count_modes; ++i) {
            if (conn->modes[i].type & DRM_MODE_TYPE_PREFERRED) {
                *chosenMode = conn->modes[i];
                break;
            }
        }

        // Encontra CRTC compatível com o encoder conectado
        uint32_t crtcId = 0;
        if (conn->encoder_id != 0) {
            if (drmModeEncoder* enc = drmModeGetEncoder(fd, conn->encoder_id)) {
                crtcId = enc->crtc_id;
                drmModeFreeEncoder(enc);
            }
        }
        if (crtcId == 0) {
            for (int i = 0; i < conn->count_encoders && crtcId == 0; ++i) {
                drmModeEncoder* enc = drmModeGetEncoder(fd, conn->encoders[i]);
                if (!enc) continue;
                for (int c = 0; c < res->count_crtcs; ++c) {
                    if (enc->possible_crtcs & (1u << c)) {
                        crtcId = res->crtcs[c];
                        break;
                    }
                }
                drmModeFreeEncoder(enc);
            }
        }

        if (crtcId == 0) {
            delete chosenMode;
            drmModeFreeConnector(conn);
            drmModeFreeResources(res);
            ::close(fd);
            continue;
        }

        drmFd_ = fd;
        connectorId_ = conn->connector_id;
        crtcId_ = crtcId;
        modeInfo_ = chosenMode;
        width_ = static_cast<int>(chosenMode->hdisplay);
        height_ = static_cast<int>(chosenMode->vdisplay);
        refreshHz_ = chosenMode->vrefresh > 0 ? static_cast<int>(chosenMode->vrefresh) : 60;
        savedCrtc_ = drmModeGetCrtc(drmFd_, crtcId_);

        drmModeFreeConnector(conn);
        drmModeFreeResources(res);
        std::fprintf(stderr, "[DRM] %s conectado: %dx%d @ %d Hz\n", path, width_, height_, refreshHz_);
        return true;
    }

    std::fprintf(stderr, "[DRM] Nenhum conector HDMI/display ativo encontrado em /dev/dri/card*\n");
    return false;
}

bool DrmContext::initGbmAndEgl() {
    gbmDev_ = gbm_create_device(drmFd_);
    if (!gbmDev_) {
        std::fprintf(stderr, "[GBM] Falha em gbm_create_device\n");
        return false;
    }

    gbmSurf_ = gbm_surface_create(gbmDev_,
                                  static_cast<uint32_t>(width_),
                                  static_cast<uint32_t>(height_),
                                  GBM_FORMAT_XRGB8888,
                                  GBM_BO_USE_SCANOUT | GBM_BO_USE_RENDERING);
    if (!gbmSurf_) {
        std::fprintf(stderr, "[GBM] Falha em gbm_surface_create\n");
        return false;
    }

    eglDisplay_ = eglGetDisplay(reinterpret_cast<EGLNativeDisplayType>(gbmDev_));
    if (eglDisplay_ == EGL_NO_DISPLAY) {
        std::fprintf(stderr, "[EGL] eglGetDisplay falhou\n");
        return false;
    }

    EGLint major = 0, minor = 0;
    if (!eglInitialize(eglDisplay_, &major, &minor)) {
        std::fprintf(stderr, "[EGL] eglInitialize falhou\n");
        return false;
    }

    if (!eglBindAPI(EGL_OPENGL_ES_API)) {
        std::fprintf(stderr, "[EGL] eglBindAPI(GLES) falhou\n");
        return false;
    }

    // Sem MSAA, sem depth/stencil para economizar RAM e banda no VideoCore IV
    const EGLint configAttribs[] = {
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
        EGL_RED_SIZE, 8,
        EGL_GREEN_SIZE, 8,
        EGL_BLUE_SIZE, 8,
        EGL_ALPHA_SIZE, 0,
        EGL_DEPTH_SIZE, 0,
        EGL_STENCIL_SIZE, 0,
        EGL_SAMPLES, 0,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
        EGL_NONE
    };

    EGLint numConfigs = 0;
    if (!eglChooseConfig(eglDisplay_, configAttribs, &eglConfig_, 1, &numConfigs) || numConfigs < 1) {
        std::fprintf(stderr, "[EGL] Nenhum EGLConfig GLES2 compativel encontrado\n");
        return false;
    }

    const EGLint ctxAttribs[] = {
        EGL_CONTEXT_CLIENT_VERSION, 2,
        EGL_NONE
    };

    eglContext_ = eglCreateContext(eglDisplay_, eglConfig_, EGL_NO_CONTEXT, ctxAttribs);
    if (eglContext_ == EGL_NO_CONTEXT) {
        std::fprintf(stderr, "[EGL] eglCreateContext falhou\n");
        return false;
    }

    eglSurface_ = eglCreateWindowSurface(eglDisplay_, eglConfig_,
                                         reinterpret_cast<EGLNativeWindowType>(gbmSurf_), nullptr);
    if (eglSurface_ == EGL_NO_SURFACE) {
        std::fprintf(stderr, "[EGL] eglCreateWindowSurface falhou\n");
        return false;
    }

    if (!eglMakeCurrent(eglDisplay_, eglSurface_, eglSurface_, eglContext_)) {
        std::fprintf(stderr, "[EGL] eglMakeCurrent falhou\n");
        return false;
    }

    eglSwapInterval(eglDisplay_, 1);
    std::fprintf(stderr, "[EGL] GLES 2.0 pronto (%s | %s)\n",
                 glGetString(GL_RENDERER), glGetString(GL_VERSION));
    return true;
}

uint32_t DrmContext::getOrCreateFbForBo(gbm_bo* bo) {
    if (auto* existing = static_cast<DrmFb*>(gbm_bo_get_user_data(bo))) {
        return existing->fbId;
    }

    const uint32_t w = gbm_bo_get_width(bo);
    const uint32_t h = gbm_bo_get_height(bo);
    const uint32_t stride = gbm_bo_get_stride(bo);
    const uint32_t handle = gbm_bo_get_handle(bo).u32;

    uint32_t fbId = 0;
    if (drmModeAddFB(drmFd_, w, h, 24, 32, stride, handle, &fbId) != 0) {
        std::fprintf(stderr, "[DRM] drmModeAddFB falhou: %s\n", std::strerror(errno));
        return 0;
    }

    auto* fb = new DrmFb{drmFd_, fbId};
    gbm_bo_set_user_data(bo, fb, fbDestroyCallback);
    return fbId;
}

bool DrmContext::swapBuffers() {
    if (!eglSwapBuffers(eglDisplay_, eglSurface_)) {
        return false;
    }

    gbm_bo* bo = gbm_surface_lock_front_buffer(gbmSurf_);
    if (!bo) {
        return false;
    }

    const uint32_t fbId = getOrCreateFbForBo(bo);
    if (fbId == 0) {
        gbm_surface_release_buffer(gbmSurf_, bo);
        return false;
    }

    if (!modeSet_) {
        auto* mode = static_cast<drmModeModeInfo*>(modeInfo_);
        if (drmModeSetCrtc(drmFd_, crtcId_, fbId, 0, 0, &connectorId_, 1, mode) != 0) {
            std::fprintf(stderr, "[DRM] drmModeSetCrtc falhou: %s\n", std::strerror(errno));
            gbm_surface_release_buffer(gbmSurf_, bo);
            return false;
        }
        modeSet_ = true;
    } else {
        bool waitingFlip = true;
        if (drmModePageFlip(drmFd_, crtcId_, fbId, DRM_MODE_PAGE_FLIP_EVENT, &waitingFlip) != 0) {
            std::fprintf(stderr, "[DRM] drmModePageFlip falhou: %s\n", std::strerror(errno));
            gbm_surface_release_buffer(gbmSurf_, bo);
            return false;
        }

        drmEventContext ev{};
        ev.version = DRM_EVENT_CONTEXT_VERSION;
        ev.page_flip_handler = pageFlipHandler;

        pollfd pfd{};
        pfd.fd = drmFd_;
        pfd.events = POLLIN;

        while (waitingFlip) {
            int ret = ::poll(&pfd, 1, 1000);
            if (ret < 0) {
                if (errno == EINTR) continue;
                break;
            }
            if (ret == 0) {
                break; // timeout de segurança
            }
            drmHandleEvent(drmFd_, &ev);
        }
    }

    if (previousBo_) {
        gbm_surface_release_buffer(gbmSurf_, previousBo_);
    }
    previousBo_ = bo;
    return true;
}

void DrmContext::shutdown() {
    if (savedCrtc_ && drmFd_ >= 0) {
        auto* c = static_cast<drmModeCrtc*>(savedCrtc_);
        drmModeSetCrtc(drmFd_, c->crtc_id, c->buffer_id, c->x, c->y,
                       &connectorId_, 1, &c->mode);
        drmModeFreeCrtc(c);
        savedCrtc_ = nullptr;
    }

    if (previousBo_ && gbmSurf_) {
        gbm_surface_release_buffer(gbmSurf_, previousBo_);
        previousBo_ = nullptr;
    }

    if (eglDisplay_ != EGL_NO_DISPLAY) {
        eglMakeCurrent(eglDisplay_, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (eglSurface_ != EGL_NO_SURFACE) eglDestroySurface(eglDisplay_, eglSurface_);
        if (eglContext_ != EGL_NO_CONTEXT) eglDestroyContext(eglDisplay_, eglContext_);
        eglTerminate(eglDisplay_);
        eglDisplay_ = EGL_NO_DISPLAY;
        eglSurface_ = EGL_NO_SURFACE;
        eglContext_ = EGL_NO_CONTEXT;
    }

    if (gbmSurf_) {
        gbm_surface_destroy(gbmSurf_);
        gbmSurf_ = nullptr;
    }
    if (gbmDev_) {
        gbm_device_destroy(gbmDev_);
        gbmDev_ = nullptr;
    }
    if (modeInfo_) {
        delete static_cast<drmModeModeInfo*>(modeInfo_);
        modeInfo_ = nullptr;
    }
    if (drmFd_ >= 0) {
        ::close(drmFd_);
        drmFd_ = -1;
    }
    modeSet_ = false;
}

} // namespace pimapper
