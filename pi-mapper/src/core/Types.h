#pragma once

#include <cstdint>
#include <string>

namespace pimapper {

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;

    bool operator==(const Vec2& o) const noexcept { return x == o.x && y == o.y; }
    bool operator!=(const Vec2& o) const noexcept { return !(*this == o); }
};

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

// Vértice compacto (16 bytes) para upload direto em VBO GLES 2.0
struct Vertex2D {
    float x;
    float y;
    float u;
    float v;
};

enum class SurfaceType : uint8_t {
    Triangle = 0,
    Quad = 1,
    GridWarp = 2,
    Hexagon = 3,
    Circle = 4
};

enum class SourceType : uint8_t {
    None = 0,
    Video = 1,
    Image = 2,
    TestPattern = 3
};

enum class TestPatternMode : uint8_t {
    Off = 0,
    Grid = 1,
    ColorBars = 2
};

inline const char* surfaceTypeToString(SurfaceType t) noexcept {
    switch (t) {
        case SurfaceType::Triangle: return "triangle";
        case SurfaceType::Quad:     return "quad";
        case SurfaceType::GridWarp: return "grid_warp";
        case SurfaceType::Hexagon:  return "hexagon";
        case SurfaceType::Circle:   return "circle";
    }
    return "quad";
}

inline SurfaceType surfaceTypeFromString(const std::string& s) noexcept {
    if (s == "triangle" || s == "0") return SurfaceType::Triangle;
    if (s == "quad" || s == "1")     return SurfaceType::Quad;
    if (s == "grid_warp" || s == "grid" || s == "2") return SurfaceType::GridWarp;
    if (s == "hexagon" || s == "3")  return SurfaceType::Hexagon;
    if (s == "circle" || s == "4")   return SurfaceType::Circle;
    return SurfaceType::Quad;
}

inline const char* sourceTypeToString(SourceType t) noexcept {
    switch (t) {
        case SourceType::None:        return "none";
        case SourceType::Video:       return "video";
        case SourceType::Image:       return "image";
        case SourceType::TestPattern: return "test_pattern";
    }
    return "none";
}

inline SourceType sourceTypeFromString(const std::string& s) noexcept {
    if (s == "video")        return SourceType::Video;
    if (s == "image")        return SourceType::Image;
    if (s == "test_pattern") return SourceType::TestPattern;
    return SourceType::None;
}

} // namespace pimapper
