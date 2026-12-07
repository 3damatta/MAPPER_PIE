#include "MediaCache.h"

#include <cstdio>
#include <unordered_set>

namespace pimapper {

std::string MediaCache::resolvePath(const std::string& sourcePath) const {
    if (sourcePath.empty()) return {};
    if (sourcePath[0] == '/') return sourcePath;
    if (mediaDir_.empty()) return sourcePath;
    if (mediaDir_.back() == '/') return mediaDir_ + sourcePath;
    return mediaDir_ + "/" + sourcePath;
}

void MediaCache::syncWithProject(const Project& project) {
    std::unordered_set<std::string> needed;

    for (const auto& s : project.surfaces) {
        if (s.sourceType != SourceType::Video || s.sourcePath.empty()) {
            continue;
        }
        const std::string fullPath = resolvePath(s.sourcePath);
        needed.insert(fullPath);

        auto it = decoders_.find(fullPath);
        if (it == decoders_.end()) {
            auto dec = std::make_unique<VideoDecoder>();
            std::string err;
            if (dec->open(fullPath, eglDisplay_, &err)) {
                dec->setLoop(s.loop);
                decoders_.emplace(fullPath, std::move(dec));
            } else {
                std::fprintf(stderr, "[MEDIA] Erro ao abrir %s: %s\n", fullPath.c_str(), err.c_str());
            }
        } else {
            it->second->setLoop(s.loop);
        }
    }

    // Libera imediatamente decodificadores que não são mais referenciados por nenhuma superfície
    for (auto it = decoders_.begin(); it != decoders_.end();) {
        if (needed.find(it->first) == needed.end()) {
            std::fprintf(stderr, "[MEDIA] Liberando decodificador sem uso: %s\n", it->first.c_str());
            it = decoders_.erase(it);
        } else {
            ++it;
        }
    }
}

void MediaCache::updateAll(double nowSec) {
    for (auto& kv : decoders_) {
        kv.second->update(nowSec);
    }
}

BoundTexture MediaCache::textureForSurface(const Surface& surface) const noexcept {
    if (surface.sourceType != SourceType::Video || surface.sourcePath.empty()) {
        return BoundTexture{};
    }
    const std::string fullPath = resolvePath(surface.sourcePath);
    auto it = decoders_.find(fullPath);
    if (it == decoders_.end()) {
        return BoundTexture{};
    }
    return it->second->texture();
}

void MediaCache::playAll() {
    for (auto& kv : decoders_) kv.second->play();
}

void MediaCache::pauseAll() {
    for (auto& kv : decoders_) kv.second->pause();
}

void MediaCache::stopAll() {
    for (auto& kv : decoders_) kv.second->stop();
}

void MediaCache::clear() {
    decoders_.clear();
}

} // namespace pimapper
