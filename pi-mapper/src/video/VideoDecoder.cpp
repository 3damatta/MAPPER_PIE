#include "VideoDecoder.h"

#include <cstdio>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/hwcontext_drm.h>
#include <libavutil/pixfmt.h>
}

namespace pimapper {

namespace {

enum AVPixelFormat selectDrmPrimeFormat(AVCodecContext* /*ctx*/, const enum AVPixelFormat* pixFmts) {
    for (const enum AVPixelFormat* p = pixFmts; *p != AV_PIX_FMT_NONE; ++p) {
        if (*p == AV_PIX_FMT_DRM_PRIME) {
            return *p;
        }
    }
    return AV_PIX_FMT_NONE;
}

} // namespace

VideoDecoder::~VideoDecoder() {
    close();
}

bool VideoDecoder::open(const std::string& filePath, EGLDisplay eglDisplay, std::string* err) {
    close();

    path_ = filePath;
    eglDisplay_ = eglDisplay;

    pfnCreateImageKHR_ = reinterpret_cast<PFNEGLCREATEIMAGEKHRPROC>(
        eglGetProcAddress("eglCreateImageKHR"));
    pfnDestroyImageKHR_ = reinterpret_cast<PFNEGLDESTROYIMAGEKHRPROC>(
        eglGetProcAddress("eglDestroyImageKHR"));
    pfnImageTargetTex2DOES_ = reinterpret_cast<PFNGLEGLIMAGETARGETTEXTURE2DOESPROC>(
        eglGetProcAddress("glEGLImageTargetTexture2DOES"));

    if (!pfnCreateImageKHR_ || !pfnDestroyImageKHR_ || !pfnImageTargetTex2DOES_) {
        if (err) *err = "Extensoes EGL DMA-BUF / GL_OES_EGL_image_external indisponiveis";
        return false;
    }

    if (avformat_open_input(&fmtCtx_, filePath.c_str(), nullptr, nullptr) < 0) {
        if (err) *err = "Falha ao abrir arquivo de video: " + filePath;
        return false;
    }

    if (avformat_find_stream_info(fmtCtx_, nullptr) < 0) {
        if (err) *err = "Falha ao ler streams do video";
        close();
        return false;
    }

    videoStreamIdx_ = av_find_best_stream(fmtCtx_, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    if (videoStreamIdx_ < 0) {
        if (err) *err = "Nenhum stream de video encontrado";
        close();
        return false;
    }

    AVStream* st = fmtCtx_->streams[videoStreamIdx_];
    if (st->codecpar->codec_id != AV_CODEC_ID_H264) {
        if (err) *err = "Codec nao suportado em hardware (exigido H.264; transcodifique no app)";
        close();
        return false;
    }

    // Exige explicitamente o decodificador por hardware V4L2 M2M (sem fallback software)
    const AVCodec* decoder = avcodec_find_decoder_by_name("h264_v4l2m2m");
    if (!decoder) {
        if (err) *err = "Decodificador hardware h264_v4l2m2m indisponivel neste FFmpeg/kernel";
        close();
        return false;
    }

    codecCtx_ = avcodec_alloc_context3(decoder);
    if (!codecCtx_) {
        close();
        return false;
    }

    if (avcodec_parameters_to_context(codecCtx_, st->codecpar) < 0) {
        close();
        return false;
    }

    codecCtx_->get_format = selectDrmPrimeFormat;
    codecCtx_->pix_fmt = AV_PIX_FMT_DRM_PRIME;

    // Configura output em DRM_PRIME para zero-copy DMA-BUF
    AVDictionary* opts = nullptr;
    av_dict_set(&opts, "num_output_buffers", "4", 0);
    av_dict_set(&opts, "num_capture_buffers", "6", 0);

    const int openRet = avcodec_open2(codecCtx_, decoder, &opts);
    av_dict_free(&opts);
    if (openRet < 0) {
        if (err) *err = "Falha ao inicializar decodificador hardware h264_v4l2m2m (/dev/video10)";
        close();
        return false;
    }

    packet_ = av_packet_alloc();
    decodedFrame_ = av_frame_alloc();
    displayedFrame_ = av_frame_alloc();
    if (!packet_ || !decodedFrame_ || !displayedFrame_) {
        close();
        return false;
    }

    width_ = st->codecpar->width;
    height_ = st->codecpar->height;
    const AVRational fr = av_guess_frame_rate(fmtCtx_, st, nullptr);
    fps_ = (fr.num > 0 && fr.den > 0) ? av_q2d(fr) : 30.0;
    if (fps_ < 1.0 || fps_ > 120.0) fps_ = 30.0;
    frameIntervalSec_ = 1.0 / fps_;
    nextFrameDueSec_ = 0.0;

    // Textura externa OES (recebe diretamente o EGLImage do DMA-BUF)
    glGenTextures(1, &glTex_);
    glBindTexture(GL_TEXTURE_EXTERNAL_OES, glTex_);
    glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_EXTERNAL_OES, 0);

    std::fprintf(stderr, "[VIDEO] HW h264_v4l2m2m aberto: %s (%dx%d @ %.2f fps)\n",
                 filePath.c_str(), width_, height_, fps_);
    return true;
}

bool VideoDecoder::update(double nowSec) {
    if (!fmtCtx_ || paused_) {
        return false;
    }

    if (nextFrameDueSec_ > 0.0 && nowSec < nextFrameDueSec_) {
        return false;
    }

    if (decodeNextFrame()) {
        nextFrameDueSec_ = (nextFrameDueSec_ == 0.0) ? (nowSec + frameIntervalSec_)
                                                     : (nextFrameDueSec_ + frameIntervalSec_);
        // Evita drift acumulado se houve atraso momentâneo
        if (nextFrameDueSec_ < nowSec) {
            nextFrameDueSec_ = nowSec + frameIntervalSec_;
        }
        return true;
    }
    return false;
}

bool VideoDecoder::decodeNextFrame() {
    while (true) {
        const int recvRet = avcodec_receive_frame(codecCtx_, decodedFrame_);
        if (recvRet == 0) {
            const bool ok = importDrmPrimeFrame(decodedFrame_);
            av_frame_unref(decodedFrame_);
            return ok;
        }
        if (recvRet != AVERROR(EAGAIN)) {
            if (recvRet == AVERROR_EOF && loop_) {
                av_seek_frame(fmtCtx_, videoStreamIdx_, 0, AVSEEK_FLAG_BACKWARD);
                avcodec_flush_buffers(codecCtx_);
                continue;
            }
            return false;
        }

        const int readRet = av_read_frame(fmtCtx_, packet_);
        if (readRet < 0) {
            if (loop_) {
                av_seek_frame(fmtCtx_, videoStreamIdx_, 0, AVSEEK_FLAG_BACKWARD);
                avcodec_flush_buffers(codecCtx_);
                continue;
            }
            avcodec_send_packet(codecCtx_, nullptr);
            return false;
        }

        if (packet_->stream_index == videoStreamIdx_) {
            avcodec_send_packet(codecCtx_, packet_);
        }
        av_packet_unref(packet_);
    }
}

bool VideoDecoder::importDrmPrimeFrame(AVFrame* frame) {
    if (frame->format != AV_PIX_FMT_DRM_PRIME) {
        std::fprintf(stderr, "[VIDEO] Frame nao esta em AV_PIX_FMT_DRM_PRIME (formato=%d)\n", frame->format);
        return false;
    }

    const auto* desc = reinterpret_cast<const AVDRMFrameDescriptor*>(frame->data[0]);
    if (!desc || desc->nb_layers < 1) {
        return false;
    }

    const AVDRMLayerDescriptor& layer = desc->layers[0];
    EGLint attribs[48];
    int idx = 0;

    attribs[idx++] = EGL_WIDTH;
    attribs[idx++] = frame->width;
    attribs[idx++] = EGL_HEIGHT;
    attribs[idx++] = frame->height;
    attribs[idx++] = EGL_LINUX_DRM_FOURCC_EXT;
    attribs[idx++] = static_cast<EGLint>(layer.format);

    static const EGLint kPlaneFd[3]     = {EGL_DMA_BUF_PLANE0_FD_EXT,     EGL_DMA_BUF_PLANE1_FD_EXT,     EGL_DMA_BUF_PLANE2_FD_EXT};
    static const EGLint kPlaneOffset[3] = {EGL_DMA_BUF_PLANE0_OFFSET_EXT, EGL_DMA_BUF_PLANE1_OFFSET_EXT, EGL_DMA_BUF_PLANE2_OFFSET_EXT};
    static const EGLint kPlanePitch[3]  = {EGL_DMA_BUF_PLANE0_PITCH_EXT,  EGL_DMA_BUF_PLANE1_PITCH_EXT,  EGL_DMA_BUF_PLANE2_PITCH_EXT};

    const int numPlanes = layer.nb_planes > 3 ? 3 : layer.nb_planes;
    for (int p = 0; p < numPlanes; ++p) {
        const auto& plane = layer.planes[p];
        const auto& obj = desc->objects[plane.object_index];
        attribs[idx++] = kPlaneFd[p];
        attribs[idx++] = obj.fd;
        attribs[idx++] = kPlaneOffset[p];
        attribs[idx++] = static_cast<EGLint>(plane.offset);
        attribs[idx++] = kPlanePitch[p];
        attribs[idx++] = static_cast<EGLint>(plane.pitch);
    }

    attribs[idx++] = EGL_NONE;

    EGLImageKHR newImg = pfnCreateImageKHR_(eglDisplay_, EGL_NO_CONTEXT,
                                            EGL_LINUX_DMA_BUF_EXT, nullptr, attribs);
    if (newImg == EGL_NO_IMAGE_KHR) {
        return false;
    }

    glBindTexture(GL_TEXTURE_EXTERNAL_OES, glTex_);
    pfnImageTargetTex2DOES_(GL_TEXTURE_EXTERNAL_OES, newImg);
    glBindTexture(GL_TEXTURE_EXTERNAL_OES, 0);

    // Libera a imagem e o DMA-BUF anteriores somente após vincular o novo frame
    releaseCurrentImage();
    currentEglImage_ = newImg;
    av_frame_unref(displayedFrame_);
    av_frame_ref(displayedFrame_, frame);
    return true;
}

void VideoDecoder::releaseCurrentImage() {
    if (currentEglImage_ != EGL_NO_IMAGE_KHR && pfnDestroyImageKHR_ && eglDisplay_ != EGL_NO_DISPLAY) {
        pfnDestroyImageKHR_(eglDisplay_, currentEglImage_);
        currentEglImage_ = EGL_NO_IMAGE_KHR;
    }
}

void VideoDecoder::stop() {
    paused_ = true;
    if (fmtCtx_ && codecCtx_ && videoStreamIdx_ >= 0) {
        av_seek_frame(fmtCtx_, videoStreamIdx_, 0, AVSEEK_FLAG_BACKWARD);
        avcodec_flush_buffers(codecCtx_);
        nextFrameDueSec_ = 0.0;
    }
}

void VideoDecoder::close() {
    releaseCurrentImage();

    if (glTex_ != 0) {
        glDeleteTextures(1, &glTex_);
        glTex_ = 0;
    }
    if (displayedFrame_) {
        av_frame_free(&displayedFrame_);
    }
    if (decodedFrame_) {
        av_frame_free(&decodedFrame_);
    }
    if (packet_) {
        av_packet_free(&packet_);
    }
    if (codecCtx_) {
        avcodec_free_context(&codecCtx_);
    }
    if (fmtCtx_) {
        avformat_close_input(&fmtCtx_);
    }

    videoStreamIdx_ = -1;
    width_ = 0;
    height_ = 0;
    nextFrameDueSec_ = 0.0;
    path_.clear();
}

} // namespace pimapper
