#pragma once

#include <array>

namespace pimapper {

// Cálculo de matriz de homografia 4x4 (column-major para OpenGL ES 2.0)
// Derivado do HomographyHelper do ofxPiMapper (MIT License, Krisjanis Rijnieks / Elliot Woods / Arturo Castro).
class Homography {
public:
    // Calcula a homografia que mapeia 4 pontos src -> dst.
    // Retorna false se o sistema for singular (pontos colineares/degenerados),
    // preenchendo outMatrix com a identidade nesse caso.
    static bool compute(const float src[4][2],
                        const float dst[4][2],
                        std::array<float, 16>& outMatrix) noexcept;

    // Preenche matriz identidade 4x4 column-major.
    static void identity(std::array<float, 16>& outMatrix) noexcept;

    // Aplica a matriz de homografia 4x4 column-major a um ponto 2D (útil para testes).
    static bool transformPoint(const std::array<float, 16>& m,
                               float x, float y,
                               float& outX, float& outY) noexcept;

private:
    static bool gaussianElimination(float* input, int cols) noexcept;
};

} // namespace pimapper
