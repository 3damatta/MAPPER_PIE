#pragma once

#include "Types.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace pimapper {

// Representa uma superfície mapeada (Triângulo, Quadrilátero, GridWarp, Hexágono ou Círculo).
// A geometria triangulada (gpuVertices_ / gpuIndices_) e a matriz de homografia (homography_)
// são pré-calculadas SOMENTE quando os vértices ou parâmetros são alterados (dirty flag),
// evitando qualquer alocação ou cálculo redundante no loop de renderização.
class Surface {
public:
    Surface() = default;
    static Surface createDefault(const std::string& id,
                                 SurfaceType type,
                                 float canvasW,
                                 float canvasH,
                                 int gridCols = 2,
                                 int gridRows = 2);

    // Identificação e metadados
    std::string id;
    std::string name;
    SurfaceType type = SurfaceType::Quad;
    int layer = 0;
    bool visible = true;
    float opacity = 1.0f;
    float brightness = 1.0f;
    bool perspectiveWarp = true;
    int gridCols = 2;
    int gridRows = 2;

    // Fonte de mídia associada
    SourceType sourceType = SourceType::None;
    std::string sourcePath;
    bool loop = true;
    float volume = 1.0f;

    // Coordenadas de controle no espaço do canvas (em pixels ou normalizadas conforme canvas)
    const std::vector<Vec2>& vertices() const noexcept { return vertices_; }
    const std::vector<Vec2>& texCoords() const noexcept { return texCoords_; }

    void setVertices(std::vector<Vec2> verts);
    void setTexCoords(std::vector<Vec2> uvs);
    bool setVertex(size_t index, Vec2 pos);
    bool setTexCoord(size_t index, Vec2 uv);
    void setGridSize(int cols, int rows, float canvasW, float canvasH);
    void setPerspectiveWarp(bool enabled);

    // Garante que a geometria pré-calculada esteja sincronizada com os vértices atuais.
    // Custo O(1) quando não houve edição.
    void ensureGeometryReady();

    // Versão monotônica da geometria (usada pelo GlRenderer para reenviar VBO apenas quando mudar).
    uint64_t geometryVersion() const noexcept { return geometryVersion_; }

    const std::vector<Vertex2D>& gpuVertices() const noexcept { return gpuVertices_; }
    const std::vector<uint16_t>& gpuIndices() const noexcept { return gpuIndices_; }
    const std::array<float, 16>& homographyMatrix() const noexcept { return homography_; }
    bool usesHomography() const noexcept {
        return perspectiveWarp && (type == SurfaceType::Quad || type == SurfaceType::Circle);
    }

private:
    void markDirty() noexcept { dirty_ = true; }
    void rebuildGeometry();

    std::vector<Vec2> vertices_;
    std::vector<Vec2> texCoords_;

    // Cache pré-calculado para envio direto ao VBO
    std::vector<Vertex2D> gpuVertices_;
    std::vector<uint16_t> gpuIndices_;
    std::array<float, 16> homography_{
        1, 0, 0, 0,
        0, 1, 0, 0,
        0, 0, 1, 0,
        0, 0, 0, 1
    };

    bool dirty_ = true;
    uint64_t geometryVersion_ = 0;
};

} // namespace pimapper
