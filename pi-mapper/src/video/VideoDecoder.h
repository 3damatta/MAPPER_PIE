#pragma once

#include "../render/GlRenderer.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>
#include <string>

struct AVFormatContext;
struct AVCodecContext;
struct AVPacket;
struct AVFrame;

namespace pimapper {

// Decodificador de vídeo H.264 estritamente por HARDWARE (V4L2 M2M / bcm2835-codec)
// com pipeline zero-copy DMA-BUF -> EGLImageKHR -> GL_TEXTURE_EXTERNAL_OES.
// Não utiliza decodificação por software nem cópias CPU->GPU.
class VideoDecoder {
public:
    VideoDecoder() = default;
    ~VideoDecoder();

    VideoDecoder(const VideoDecoder&) = delete;
    VideoDecoder& operator=(const VideoDecoder&) = delete;

    bool open(const std::string& filePath, EGLDisplay eglDisplay, std::string* err = nullptr);
    void close();

    // Atualiza o frame conforme o relógio monotônico (em segundos).
    // Retorna true se um novo frame foi publicado na textura GPU.
    bool update(double nowSec);

    void play() noexcept { paused_ = false; }
    void pause() noexcept { paused_ = true; }
    void stop();
    void setLoop(bool loop) noexcept { loop_ = loop; }

    bool isOpen() const noexcept { return fmtCtx_ != nullptr; }
    bool isPaused() const noexcept { return paused_; }
    bool isLooping() const noexcept { return loop_; }
    int width() const noexcept { return width_; }
    int height() const noexcept { return height_; }
    double fps() const noexcept { return fps_; }
    const std::string& path() const noexcept { return path_; }

    BoundTexture texture() const noexcept {
        return BoundTexture{glTex_, true};
    }

private:
    bool decodeNextFrame();
    bool importDrmPrimeFrame(AVFrame* frame);
    void releaseCurrentImage();

    std::string path_;
    EGLDisplay eglDisplay_ = EGL_NO_DISPLAY;

    AVFormatContext* fmtCtx_ = nullptr;
    AVCodecContext* codecCtx_ = nullptr;
    AVPacket* packet_ = nullptr;
    AVFrame* decodedFrame_ = nullptr;
    AVFrame* displayedFrame_ = nullptr; // Mantém o DMA-BUF vivo enquanto a GPU amostra

    int videoStreamIdx_ = -1;
    int width_ = 0;
    int height_ = 0;
    double fps_ = 30.0;
    double frameIntervalSec_ = 1.0 / 30.0;
    double nextFrameDueSec_ = 0.0;

    bool loop_ = true;
    bool paused_ = false;

    GLuint glTex_ = 0;
    EGLImageKHR currentEglImage_ = EGL_NO_IMAGE_KHR;

    PFNEGLCREATEIMAGEKHRPROC pfnCreateImageKHR_ = nullptr;
    PFNEGLDESTROYIMAGEKHRPROC pfnDestroyImageKHR_ = nullptr;
    PFNGLEGLIMAGETARGETTEXTURE2DOESPROC pfnImageTargetTex2DOES_ = nullptr;
};

} // namespace pimapper
