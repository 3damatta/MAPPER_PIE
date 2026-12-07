#include "core/Homography.h"
#include "core/Project.h"
#include "core/Surface.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

int gFailures = 0;

void expect(bool cond, const char* msg) {
    if (!cond) {
        std::fprintf(stderr, "[FALHA] %s\n", msg);
        ++gFailures;
    }
}

void expectNear(float a, float b, float eps, const char* msg) {
    if (std::fabs(a - b) > eps) {
        std::fprintf(stderr, "[FALHA] %s (esperado=%.4f, obtido=%.4f)\n", msg, b, a);
        ++gFailures;
    }
}

void testHomographyExactMapping() {
    const float src[4][2] = {{0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}};
    const float dst[4][2] = {{100.0f, 80.0f}, {920.0f, 120.0f}, {1100.0f, 650.0f}, {140.0f, 600.0f}};

    std::array<float, 16> H{};
    expect(pimapper::Homography::compute(src, dst, H), "Homografia valida deve convergir");

    for (int i = 0; i < 4; ++i) {
        float x = 0.0f, y = 0.0f;
        expect(pimapper::Homography::transformPoint(H, src[i][0], src[i][1], x, y),
               "Transformacao do canto deve ser valida");
        expectNear(x, dst[i][0], 1e-2f, "Coordenada X projetada");
        expectNear(y, dst[i][1], 1e-2f, "Coordenada Y projetada");
    }
}

void testHomographyDegenerate() {
    // 4 pontos colineares -> sistema singular
    const float src[4][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
    const float dst[4][2] = {{0, 0}, {10, 0}, {20, 0}, {30, 0}};
    std::array<float, 16> H{};
    expect(!pimapper::Homography::compute(src, dst, H), "Homografia degenerada deve retornar false");
    expectNear(H[0], 1.0f, 1e-5f, "Fallback deve retornar identidade");
    expectNear(H[15], 1.0f, 1e-5f, "Fallback deve retornar identidade[15]");
}

void testSurfaceGeometryCaching() {
    auto quad = pimapper::Surface::createDefault("q1", pimapper::SurfaceType::Quad, 1280.0f, 720.0f);
    expect(quad.gpuVertices().size() == 4, "Quad deve gerar 4 vertices GPU");
    expect(quad.gpuIndices().size() == 6, "Quad deve gerar 6 indices (2 triangulos)");
    const uint64_t v1 = quad.geometryVersion();

    // Sem edicao, ensureGeometryReady nao deve incrementar a versao (zero re-upload VBO)
    quad.ensureGeometryReady();
    expect(quad.geometryVersion() == v1, "Geometria inalterada nao deve mudar versao");

    // Apos mover vertice, deve marcar dirty e atualizar versao
    expect(quad.setVertex(0, {50.0f, 60.0f}), "setVertex valido");
    quad.ensureGeometryReady();
    expect(quad.geometryVersion() == v1 + 1, "Mover vertice deve incrementar versao da geometria");

    // GridWarp 3x2 -> (3+1)*(2+1) = 12 vertices, 3*2*6 = 36 indices
    auto grid = pimapper::Surface::createDefault("g1", pimapper::SurfaceType::GridWarp, 1280.0f, 720.0f, 3, 2);
    expect(grid.gpuVertices().size() == 12, "GridWarp 3x2 deve ter 12 vertices");
    expect(grid.gpuIndices().size() == 36, "GridWarp 3x2 deve ter 36 indices");

    // Hexagono -> 7 vertices (1 centro + 6 externos), 18 indices (6 triangulos)
    auto hex = pimapper::Surface::createDefault("h1", pimapper::SurfaceType::Hexagon, 1280.0f, 720.0f);
    expect(hex.gpuVertices().size() == 7, "Hexagono deve ter 7 vertices");
    expect(hex.gpuIndices().size() == 18, "Hexagono deve ter 18 indices");
}

void testProjectJsonRoundtrip() {
    pimapper::Project orig;
    orig.name = "palco_principal";
    orig.canvasWidth = 1280;
    orig.canvasHeight = 720;

    auto s1 = pimapper::Surface::createDefault("s1", pimapper::SurfaceType::Quad, 1280.0f, 720.0f);
    s1.layer = 2;
    s1.sourceType = pimapper::SourceType::Video;
    s1.sourcePath = "intro_720p.mp4";
    s1.opacity = 0.85f;

    auto s2 = pimapper::Surface::createDefault("s2", pimapper::SurfaceType::Triangle, 1280.0f, 720.0f);
    s2.layer = 1;
    s2.sourceType = pimapper::SourceType::Video;
    s2.sourcePath = "intro_720p.mp4";

    orig.surfaces.push_back(s1);
    orig.surfaces.push_back(s2);

    const std::string json = orig.toJson();
    pimapper::Project loaded;
    std::string err;
    expect(pimapper::Project::fromJson(json, loaded, &err), "fromJson deve suceder");
    expect(loaded.name == "palco_principal", "Nome do projeto preservado");
    expect(loaded.surfaces.size() == 2, "Quantidade de superficies preservada");
    // Deve estar ordenado por camada (s2 camada 1 antes de s1 camada 2)
    expect(loaded.surfaces[0].id == "s2", "Ordenacao por layer (camada 1 primeiro)");
    expect(loaded.surfaces[1].id == "s1", "Ordenacao por layer (camada 2 depois)");
    expectNear(loaded.surfaces[1].opacity, 0.85f, 1e-3f, "Opacidade preservada");
    expect(loaded.surfaces[1].sourcePath == "intro_720p.mp4", "Caminho de video preservado");
}

void testLegacyXmlImport() {
    const std::string xml = R"(
    <surfaces>
      <surface type="1">
        <source>
          <source-type>video</source-type>
          <source-name>demo.mp4</source-name>
          <source-loop>1</source-loop>
        </source>
        <properties>
          <perspectiveWarping>1</perspectiveWarping>
        </properties>
        <vertices>
          <vertex><x>0</x><y>0</y></vertex>
          <vertex><x>1280</x><y>0</y></vertex>
          <vertex><x>1280</x><y>720</y></vertex>
          <vertex><x>0</x><y>720</y></vertex>
        </vertices>
        <texCoords>
          <texCoord><x>0</x><y>0</y></texCoord>
          <texCoord><x>1</x><y>0</y></texCoord>
          <texCoord><x>1</x><y>1</y></texCoord>
          <texCoord><x>0</x><y>1</y></texCoord>
        </texCoords>
      </surface>
    </surfaces>)";

    pimapper::Project proj;
    std::string err;
    expect(pimapper::Project::fromLegacyXml(xml, proj, &err), "Importacao XML legado deve suceder");
    expect(proj.surfaces.size() == 1, "1 superficie importada do XML");
    expect(proj.surfaces[0].type == pimapper::SurfaceType::Quad, "Tipo Quad reconhecido");
    expect(proj.surfaces[0].sourceType == pimapper::SourceType::Video, "Fonte video reconhecida");
    expect(proj.surfaces[0].sourcePath == "demo.mp4", "Nome do video reconhecido");
    expect(proj.surfaces[0].vertices().size() == 4, "4 vertices importados");
}

} // namespace

int main() {
    testHomographyExactMapping();
    testHomographyDegenerate();
    testSurfaceGeometryCaching();
    testProjectJsonRoundtrip();
    testLegacyXmlImport();

    if (gFailures == 0) {
        std::fprintf(stdout, "[OK] Todos os testes unitarios do pimapper_core passaram!\n");
        return 0;
    }
    std::fprintf(stderr, "[ERRO] %d falha(s) encontrada(s).\n", gFailures);
    return 1;
}
