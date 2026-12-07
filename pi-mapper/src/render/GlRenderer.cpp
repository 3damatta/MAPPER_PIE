#include "GlRenderer.h"
#include "../core/Homography.h"

#include <cstdio>
#include <unordered_set>

namespace pimapper {

namespace {

constexpr const char* kVertexShaderSrc = R"(
attribute vec2 aPos;
attribute vec2 aUv;
uniform mat4 uProj;
uniform mat4 uHomography;
varying vec2 vUv;
void main() {
    vUv = aUv;
    gl_Position = uProj * (uHomography * vec4(aPos, 0.0, 1.0));
}
)";

constexpr const char* kFragExternalSrc = R"(
#extension GL_OES_EGL_image_external : require
precision mediump float;
uniform samplerExternalOES uTex;
uniform float uOpacity;
uniform float uBrightness;
uniform float uIsCircle;
varying vec2 vUv;
void main() {
    if (uIsCircle > 0.5) {
        vec2 d = vUv - vec2(0.5, 0.5);
        if (dot(d, d) > 0.25) discard;
    }
    vec4 c = texture2D(uTex, vUv);
    gl_FragColor = vec4(c.rgb * uBrightness, c.a * uOpacity);
}
)";

constexpr const char* kFrag2DSrc = R"(
precision mediump float;
uniform sampler2D uTex;
uniform float uOpacity;
uniform float uBrightness;
uniform float uIsCircle;
varying vec2 vUv;
void main() {
    if (uIsCircle > 0.5) {
        vec2 d = vUv - vec2(0.5, 0.5);
        if (dot(d, d) > 0.25) discard;
    }
    vec4 c = texture2D(uTex, vUv);
    gl_FragColor = vec4(c.rgb * uBrightness, c.a * uOpacity);
}
)";

// Shader procedural para calibração (grade de alinhamento + barras de cor) — zero RAM de textura
constexpr const char* kFragPatternSrc = R"(
precision mediump float;
uniform float uOpacity;
uniform float uBrightness;
uniform float uIsCircle;
uniform float uPatternMode;
varying vec2 vUv;
void main() {
    if (uIsCircle > 0.5) {
        vec2 d = vUv - vec2(0.5, 0.5);
        if (dot(d, d) > 0.25) discard;
    }
    vec3 col = vec3(0.12, 0.12, 0.14);
    if (uPatternMode < 1.5) {
        // Grade 16x9 + borda branca + cruz central vermelha
        vec2 g = abs(fract(vUv * vec2(16.0, 9.0) - 0.5) - 0.5);
        float line = step(0.47, max(g.x, g.y));
        float border = step(0.992, max(abs(vUv.x - 0.5) * 2.0, abs(vUv.y - 0.5) * 2.0));
        float crossH = step(abs(vUv.y - 0.5), 0.003) * step(abs(vUv.x - 0.5), 0.08);
        float crossV = step(abs(vUv.x - 0.5), 0.002) * step(abs(vUv.y - 0.5), 0.12);
        col = mix(col, vec3(0.45, 0.55, 0.70), line);
        col = mix(col, vec3(1.0, 1.0, 1.0), border);
        col = mix(col, vec3(1.0, 0.2, 0.2), max(crossH, crossV));
    } else {
        // Barras de cor (7 faixas verticais)
        float b = floor(clamp(vUv.x, 0.0, 0.999) * 7.0);
        if (b < 0.5) col = vec3(0.9, 0.9, 0.9);
        else if (b < 1.5) col = vec3(0.9, 0.9, 0.0);
        else if (b < 2.5) col = vec3(0.0, 0.9, 0.9);
        else if (b < 3.5) col = vec3(0.0, 0.9, 0.0);
        else if (b < 4.5) col = vec3(0.9, 0.0, 0.9);
        else if (b < 5.5) col = vec3(0.9, 0.0, 0.0);
        else col = vec3(0.0, 0.0, 0.9);
    }
    gl_FragColor = vec4(col * uBrightness, uOpacity);
}
)";

} // namespace

GlRenderer::~GlRenderer() {
    shutdown();
}

GLuint GlRenderer::compileShader(GLenum type, const char* src) {
    GLuint sh = glCreateShader(type);
    glShaderSource(sh, 1, &src, nullptr);
    glCompileShader(sh);
    GLint ok = 0;
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512];
        glGetShaderInfoLog(sh, sizeof(log), nullptr, log);
        std::fprintf(stderr, "[GL] Erro compilando shader: %s\n", log);
        glDeleteShader(sh);
        return 0;
    }
    return sh;
}

bool GlRenderer::buildProgram(const char* vsSrc, const char* fsSrc, ShaderProg& out) {
    GLuint vs = compileShader(GL_VERTEX_SHADER, vsSrc);
    GLuint fs = compileShader(GL_FRAGMENT_SHADER, fsSrc);
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return false;
    }

    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[512];
        glGetProgramInfoLog(prog, sizeof(log), nullptr, log);
        std::fprintf(stderr, "[GL] Erro linkando programa: %s\n", log);
        glDeleteProgram(prog);
        return false;
    }

    out.id = prog;
    out.aPos = glGetAttribLocation(prog, "aPos");
    out.aUv = glGetAttribLocation(prog, "aUv");
    out.uProj = glGetUniformLocation(prog, "uProj");
    out.uHomography = glGetUniformLocation(prog, "uHomography");
    out.uTex = glGetUniformLocation(prog, "uTex");
    out.uOpacity = glGetUniformLocation(prog, "uOpacity");
    out.uBrightness = glGetUniformLocation(prog, "uBrightness");
    out.uIsCircle = glGetUniformLocation(prog, "uIsCircle");
    out.uPatternMode = glGetUniformLocation(prog, "uPatternMode");
    return true;
}

bool GlRenderer::init(int viewportW, int viewportH) {
    viewportW_ = viewportW;
    viewportH_ = viewportH;

    if (!buildProgram(kVertexShaderSrc, kFrag2DSrc, prog2D_) ||
        !buildProgram(kVertexShaderSrc, kFragPatternSrc, progPattern_)) {
        return false;
    }

    // External OES pode não estar disponível em ambientes sem extensão, mas no VC4/Mesa está.
    if (!buildProgram(kVertexShaderSrc, kFragExternalSrc, progExternal_)) {
        std::fprintf(stderr, "[GL] Aviso: GL_OES_EGL_image_external indisponivel\n");
    }

    // VBO estático para padrão de teste em tela cheia (coordenadas NDC -1..1)
    const Vertex2D quad[4] = {
        {0.0f, 0.0f, 0.0f, 0.0f},
        {1.0f, 0.0f, 1.0f, 0.0f},
        {0.0f, 1.0f, 0.0f, 1.0f},
        {1.0f, 1.0f, 1.0f, 1.0f}
    };
    glGenBuffers(1, &fullscreenVbo_);
    glBindBuffer(GL_ARRAY_BUFFER, fullscreenVbo_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    glViewport(0, 0, viewportW_, viewportH_);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);

    updateOrthoProjection(viewportW_, viewportH_);
    return true;
}

void GlRenderer::updateOrthoProjection(int canvasW, int canvasH) {
    if (canvasW == lastCanvasW_ && canvasH == lastCanvasH_) {
        return;
    }
    lastCanvasW_ = canvasW;
    lastCanvasH_ = canvasH;

    // Projeção ortográfica 2D: (0,0) no canto superior esquerdo -> (canvasW, canvasH) inferior direito
    const float sx = 2.0f / static_cast<float>(canvasW);
    const float sy = -2.0f / static_cast<float>(canvasH);
    orthoProj_ = {
         sx,  0.0f, 0.0f, 0.0f,
        0.0f,  sy,  0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
       -1.0f, 1.0f, 0.0f, 1.0f
    };
}

void GlRenderer::beginFrame(int canvasW, int canvasH) {
    updateOrthoProjection(canvasW, canvasH);
    glClear(GL_COLOR_BUFFER_BIT);
}

void GlRenderer::drawFullscreenTestPattern(TestPatternMode mode) {
    if (mode == TestPatternMode::Off) return;

    std::array<float, 16> unitProj = {
         2.0f,  0.0f, 0.0f, 0.0f,
         0.0f, -2.0f, 0.0f, 0.0f,
         0.0f,  0.0f, 1.0f, 0.0f,
        -1.0f,  1.0f, 0.0f, 1.0f
    };
    std::array<float, 16> idMat;
    Homography::identity(idMat);

    glUseProgram(progPattern_.id);
    glUniformMatrix4fv(progPattern_.uProj, 1, GL_FALSE, unitProj.data());
    glUniformMatrix4fv(progPattern_.uHomography, 1, GL_FALSE, idMat.data());
    glUniform1f(progPattern_.uOpacity, 1.0f);
    glUniform1f(progPattern_.uBrightness, 1.0f);
    glUniform1f(progPattern_.uIsCircle, 0.0f);
    glUniform1f(progPattern_.uPatternMode, mode == TestPatternMode::Grid ? 1.0f : 2.0f);

    glBindBuffer(GL_ARRAY_BUFFER, fullscreenVbo_);
    glEnableVertexAttribArray(static_cast<GLuint>(progPattern_.aPos));
    glEnableVertexAttribArray(static_cast<GLuint>(progPattern_.aUv));
    glVertexAttribPointer(static_cast<GLuint>(progPattern_.aPos), 2, GL_FLOAT, GL_FALSE,
                          sizeof(Vertex2D), reinterpret_cast<const void*>(0));
    glVertexAttribPointer(static_cast<GLuint>(progPattern_.aUv), 2, GL_FLOAT, GL_FALSE,
                          sizeof(Vertex2D), reinterpret_cast<const void*>(sizeof(float) * 2));
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

GlRenderer::SurfaceGpuMesh& GlRenderer::syncSurfaceMesh(Surface& surface) {
    surface.ensureGeometryReady();
    auto& gpu = meshCache_[surface.id];
    if (gpu.vbo == 0) {
        glGenBuffers(1, &gpu.vbo);
        glGenBuffers(1, &gpu.ibo);
    }

    if (gpu.uploadedVersion != surface.geometryVersion()) {
        const auto& verts = surface.gpuVertices();
        const auto& indices = surface.gpuIndices();

        glBindBuffer(GL_ARRAY_BUFFER, gpu.vbo);
        glBufferData(GL_ARRAY_BUFFER,
                     static_cast<GLsizeiptr>(verts.size() * sizeof(Vertex2D)),
                     verts.data(),
                     GL_STATIC_DRAW);

        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gpu.ibo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                     static_cast<GLsizeiptr>(indices.size() * sizeof(uint16_t)),
                     indices.data(),
                     GL_STATIC_DRAW);

        gpu.indexCount = static_cast<GLsizei>(indices.size());
        gpu.uploadedVersion = surface.geometryVersion();
    }

    return gpu;
}

void GlRenderer::drawSurface(Surface& surface, const BoundTexture& tex) {
    if (!surface.visible || surface.opacity <= 0.001f) {
        return;
    }

    SurfaceGpuMesh& gpu = syncSurfaceMesh(surface);
    if (gpu.indexCount <= 0) {
        return;
    }

    const ShaderProg* prog = &progPattern_;
    if (tex.textureId != 0) {
        if (tex.isExternalOes && progExternal_.id != 0) {
            prog = &progExternal_;
        } else {
            prog = &prog2D_;
        }
    }

    glUseProgram(prog->id);
    glUniformMatrix4fv(prog->uProj, 1, GL_FALSE, orthoProj_.data());
    glUniformMatrix4fv(prog->uHomography, 1, GL_FALSE, surface.homographyMatrix().data());
    glUniform1f(prog->uOpacity, surface.opacity);
    glUniform1f(prog->uBrightness, surface.brightness);
    glUniform1f(prog->uIsCircle, surface.type == SurfaceType::Circle ? 1.0f : 0.0f);

    if (prog == &progPattern_) {
        glUniform1f(prog->uPatternMode, 1.0f);
    } else {
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(tex.isExternalOes ? GL_TEXTURE_EXTERNAL_OES : GL_TEXTURE_2D, tex.textureId);
        glUniform1i(prog->uTex, 0);
    }

    glBindBuffer(GL_ARRAY_BUFFER, gpu.vbo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gpu.ibo);
    glEnableVertexAttribArray(static_cast<GLuint>(prog->aPos));
    glEnableVertexAttribArray(static_cast<GLuint>(prog->aUv));
    glVertexAttribPointer(static_cast<GLuint>(prog->aPos), 2, GL_FLOAT, GL_FALSE,
                          sizeof(Vertex2D), reinterpret_cast<const void*>(0));
    glVertexAttribPointer(static_cast<GLuint>(prog->aUv), 2, GL_FLOAT, GL_FALSE,
                          sizeof(Vertex2D), reinterpret_cast<const void*>(sizeof(float) * 2));

    glDrawElements(GL_TRIANGLES, gpu.indexCount, GL_UNSIGNED_SHORT, nullptr);
}

void GlRenderer::pruneUnusedMeshes(const Project& project) {
    std::unordered_set<std::string> active;
    active.reserve(project.surfaces.size());
    for (const auto& s : project.surfaces) {
        active.insert(s.id);
    }

    for (auto it = meshCache_.begin(); it != meshCache_.end();) {
        if (active.find(it->first) == active.end()) {
            if (it->second.vbo) glDeleteBuffers(1, &it->second.vbo);
            if (it->second.ibo) glDeleteBuffers(1, &it->second.ibo);
            it = meshCache_.erase(it);
        } else {
            ++it;
        }
    }
}

void GlRenderer::shutdown() {
    for (auto& kv : meshCache_) {
        if (kv.second.vbo) glDeleteBuffers(1, &kv.second.vbo);
        if (kv.second.ibo) glDeleteBuffers(1, &kv.second.ibo);
    }
    meshCache_.clear();

    if (fullscreenVbo_) {
        glDeleteBuffers(1, &fullscreenVbo_);
        fullscreenVbo_ = 0;
    }
    if (progExternal_.id) { glDeleteProgram(progExternal_.id); progExternal_.id = 0; }
    if (prog2D_.id)       { glDeleteProgram(prog2D_.id); prog2D_.id = 0; }
    if (progPattern_.id)  { glDeleteProgram(progPattern_.id); progPattern_.id = 0; }
}

} // namespace pimapper
