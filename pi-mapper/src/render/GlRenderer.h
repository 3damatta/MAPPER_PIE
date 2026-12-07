#pragma once

#include "../core/Project.h"

#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>
#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>

namespace pimapper {

struct BoundTexture {
    GLuint textureId = 0;
    bool isExternalOes = false; // true = GL_TEXTURE_EXTERNAL_OES (zero-copy DMA-BUF)
};

// Renderer OpenGL ES 2.0 minimalista para VideoCore IV:
// - Shaders mínimos (External OES para vídeo HW, 2D para imagem, procedural para padrão de teste)
// - VBO/IBO estático por superfície atualizado apenas quando geometryVersion() muda
// - Zero alocações dinâmicas no hot-path de desenho
class GlRenderer {
public:
    GlRenderer() = default;
    ~GlRenderer();

    GlRenderer(const GlRenderer&) = delete;
    GlRenderer& operator=(const GlRenderer&) = delete;

    bool init(int viewportW, int viewportH);
    void shutdown();

    void beginFrame(int canvasW, int canvasH);

    // Desenha padrão de teste em tela cheia (grade ou barras de cor) sem textura em RAM.
    void drawFullscreenTestPattern(TestPatternMode mode);

    // Desenha uma superfície usando a textura associada (ou padrão de teste se textureId == 0).
    void drawSurface(Surface& surface, const BoundTexture& tex);

    // Remove VBOs de superfícies que não existem mais no projeto.
    void pruneUnusedMeshes(const Project& project);

private:
    struct ShaderProg {
        GLuint id = 0;
        GLint aPos = -1;
        GLint aUv = -1;
        GLint uProj = -1;
        GLint uHomography = -1;
        GLint uTex = -1;
        GLint uOpacity = -1;
        GLint uBrightness = -1;
        GLint uIsCircle = -1;
        GLint uPatternMode = -1;
    };

    struct SurfaceGpuMesh {
        GLuint vbo = 0;
        GLuint ibo = 0;
        GLsizei indexCount = 0;
        uint64_t uploadedVersion = 0;
    };

    static GLuint compileShader(GLenum type, const char* src);
    static bool buildProgram(const char* vsSrc, const char* fsSrc, ShaderProg& out);
    SurfaceGpuMesh& syncSurfaceMesh(Surface& surface);
    void updateOrthoProjection(int canvasW, int canvasH);

    int viewportW_ = 1280;
    int viewportH_ = 720;
    int lastCanvasW_ = 0;
    int lastCanvasH_ = 0;
    std::array<float, 16> orthoProj_{};

    ShaderProg progExternal_{};
    ShaderProg prog2D_{};
    ShaderProg progPattern_{};

    GLuint fullscreenVbo_ = 0;
    std::unordered_map<std::string, SurfaceGpuMesh> meshCache_;
};

} // namespace pimapper
