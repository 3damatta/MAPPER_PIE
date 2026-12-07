#include "Surface.h"
#include "Homography.h"

#include <algorithm>
#include <cmath>

namespace pimapper {

namespace {
constexpr float kPi = 3.14159265358979323846f;
} // namespace

Surface Surface::createDefault(const std::string& id,
                               SurfaceType type,
                               float canvasW,
                               float canvasH,
                               int gridCols,
                               int gridRows) {
    Surface s;
    s.id = id;
    s.name = id;
    s.type = type;
    s.gridCols = std::max(1, gridCols);
    s.gridRows = std::max(1, gridRows);

    const float cx = canvasW * 0.5f;
    const float cy = canvasH * 0.5f;
    const float hw = canvasW * 0.25f;
    const float hh = canvasH * 0.25f;

    switch (type) {
        case SurfaceType::Triangle: {
            s.vertices_ = {
                {cx, cy - hh},
                {cx + hw, cy + hh},
                {cx - hw, cy + hh}
            };
            s.texCoords_ = {
                {0.5f, 0.0f},
                {1.0f, 1.0f},
                {0.0f, 1.0f}
            };
            s.perspectiveWarp = false;
            break;
        }
        case SurfaceType::Quad:
        case SurfaceType::Circle: {
            s.vertices_ = {
                {cx - hw, cy - hh},
                {cx + hw, cy - hh},
                {cx + hw, cy + hh},
                {cx - hw, cy + hh}
            };
            s.texCoords_ = {
                {0.0f, 0.0f},
                {1.0f, 0.0f},
                {1.0f, 1.0f},
                {0.0f, 1.0f}
            };
            s.perspectiveWarp = true;
            break;
        }
        case SurfaceType::GridWarp: {
            s.perspectiveWarp = false;
            s.setGridSize(s.gridCols, s.gridRows, canvasW, canvasH);
            break;
        }
        case SurfaceType::Hexagon: {
            s.perspectiveWarp = false;
            const float radius = std::min(hw, hh);
            // Índice 0: centro; 1..6: vértices externos (compatível com ofxPiMapper HexagonSurface)
            s.vertices_.reserve(7);
            s.texCoords_.reserve(7);
            s.vertices_.push_back({cx, cy});
            s.texCoords_.push_back({0.5f, 0.5f});
            for (int i = 0; i < 6; ++i) {
                const float angle = (kPi / 3.0f) * static_cast<float>(i) - kPi * 0.5f;
                const float dx = std::cos(angle);
                const float dy = std::sin(angle);
                s.vertices_.push_back({cx + dx * radius, cy + dy * radius});
                s.texCoords_.push_back({0.5f + dx * 0.5f, 0.5f + dy * 0.5f});
            }
            break;
        }
    }

    s.markDirty();
    s.ensureGeometryReady();
    return s;
}

void Surface::setVertices(std::vector<Vec2> verts) {
    vertices_ = std::move(verts);
    markDirty();
}

void Surface::setTexCoords(std::vector<Vec2> uvs) {
    texCoords_ = std::move(uvs);
    markDirty();
}

bool Surface::setVertex(size_t index, Vec2 pos) {
    if (index >= vertices_.size()) {
        return false;
    }
    if (vertices_[index] != pos) {
        vertices_[index] = pos;
        markDirty();
    }
    return true;
}

bool Surface::setTexCoord(size_t index, Vec2 uv) {
    if (index >= texCoords_.size()) {
        return false;
    }
    if (texCoords_[index] != uv) {
        texCoords_[index] = uv;
        markDirty();
    }
    return true;
}

void Surface::setGridSize(int cols, int rows, float canvasW, float canvasH) {
    gridCols = std::max(1, cols);
    gridRows = std::max(1, rows);

    const int colsV = gridCols + 1;
    const int rowsV = gridRows + 1;
    vertices_.clear();
    texCoords_.clear();
    vertices_.reserve(static_cast<size_t>(colsV * rowsV));
    texCoords_.reserve(static_cast<size_t>(colsV * rowsV));

    const float x0 = canvasW * 0.25f;
    const float y0 = canvasH * 0.25f;
    const float w = canvasW * 0.5f;
    const float h = canvasH * 0.5f;

    for (int r = 0; r < rowsV; ++r) {
        const float v = static_cast<float>(r) / static_cast<float>(gridRows);
        for (int c = 0; c < colsV; ++c) {
            const float u = static_cast<float>(c) / static_cast<float>(gridCols);
            vertices_.push_back({x0 + u * w, y0 + v * h});
            texCoords_.push_back({u, v});
        }
    }
    markDirty();
}

void Surface::setPerspectiveWarp(bool enabled) {
    if (perspectiveWarp != enabled) {
        perspectiveWarp = enabled;
        markDirty();
    }
}

void Surface::ensureGeometryReady() {
    if (!dirty_) {
        return;
    }
    rebuildGeometry();
    dirty_ = false;
    ++geometryVersion_;
}

void Surface::rebuildGeometry() {
    gpuVertices_.clear();
    gpuIndices_.clear();
    Homography::identity(homography_);

    const size_t nVerts = vertices_.size();
    if (nVerts == 0) {
        return;
    }

    auto uvAt = [&](size_t idx) -> Vec2 {
        if (idx < texCoords_.size()) {
            return texCoords_[idx];
        }
        return {0.0f, 0.0f};
    };

    switch (type) {
        case SurfaceType::Triangle: {
            if (nVerts < 3) return;
            gpuVertices_.resize(3);
            for (size_t i = 0; i < 3; ++i) {
                const Vec2 uv = uvAt(i);
                gpuVertices_[i] = {vertices_[i].x, vertices_[i].y, uv.x, uv.y};
            }
            gpuIndices_ = {0, 1, 2};
            break;
        }

        case SurfaceType::Quad:
        case SurfaceType::Circle: {
            if (nVerts < 4) return;
            if (perspectiveWarp) {
                // Mapeia quadrado unitário [0,1]x[0,1] para os 4 vértices de destino via homografia 4x4.
                // Isso evita o bug do ofxPiMapper original que copiava ofMesh a cada frame.
                const float src[4][2] = {
                    {0.0f, 0.0f},
                    {1.0f, 0.0f},
                    {1.0f, 1.0f},
                    {0.0f, 1.0f}
                };
                const float dst[4][2] = {
                    {vertices_[0].x, vertices_[0].y},
                    {vertices_[1].x, vertices_[1].y},
                    {vertices_[2].x, vertices_[2].y},
                    {vertices_[3].x, vertices_[3].y}
                };
                Homography::compute(src, dst, homography_);

                gpuVertices_.resize(4);
                for (size_t i = 0; i < 4; ++i) {
                    const Vec2 uv = uvAt(i);
                    gpuVertices_[i] = {src[i][0], src[i][1], uv.x, uv.y};
                }
            } else {
                gpuVertices_.resize(4);
                for (size_t i = 0; i < 4; ++i) {
                    const Vec2 uv = uvAt(i);
                    gpuVertices_[i] = {vertices_[i].x, vertices_[i].y, uv.x, uv.y};
                }
            }
            gpuIndices_ = {0, 1, 2, 0, 2, 3};
            break;
        }

        case SurfaceType::GridWarp: {
            const int colsV = gridCols + 1;
            const int rowsV = gridRows + 1;
            const size_t expected = static_cast<size_t>(colsV * rowsV);
            if (nVerts < expected) return;

            gpuVertices_.resize(expected);
            for (size_t i = 0; i < expected; ++i) {
                const Vec2 uv = uvAt(i);
                gpuVertices_[i] = {vertices_[i].x, vertices_[i].y, uv.x, uv.y};
            }

            gpuIndices_.reserve(static_cast<size_t>(gridCols * gridRows * 6));
            for (int r = 0; r < gridRows; ++r) {
                for (int c = 0; c < gridCols; ++c) {
                    const uint16_t a = static_cast<uint16_t>(r * colsV + c);
                    const uint16_t b = static_cast<uint16_t>(a + 1);
                    const uint16_t d = static_cast<uint16_t>((r + 1) * colsV + c);
                    const uint16_t e = static_cast<uint16_t>(d + 1);
                    gpuIndices_.push_back(a);
                    gpuIndices_.push_back(b);
                    gpuIndices_.push_back(e);
                    gpuIndices_.push_back(a);
                    gpuIndices_.push_back(e);
                    gpuIndices_.push_back(d);
                }
            }
            break;
        }

        case SurfaceType::Hexagon: {
            if (nVerts < 7) return;
            gpuVertices_.resize(7);
            for (size_t i = 0; i < 7; ++i) {
                const Vec2 uv = uvAt(i);
                gpuVertices_[i] = {vertices_[i].x, vertices_[i].y, uv.x, uv.y};
            }
            // Leque de 6 triângulos a partir do centro (índice 0)
            gpuIndices_ = {
                0, 1, 2,
                0, 2, 3,
                0, 3, 4,
                0, 4, 5,
                0, 5, 6,
                0, 6, 1
            };
            break;
        }
    }
}

} // namespace pimapper
