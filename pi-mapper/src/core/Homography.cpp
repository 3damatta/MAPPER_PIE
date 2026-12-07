#include "Homography.h"

#include <cmath>

namespace pimapper {

void Homography::identity(std::array<float, 16>& outMatrix) noexcept {
    outMatrix = {
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f
    };
}

bool Homography::gaussianElimination(float* A, int n) noexcept {
    constexpr float kEps = 1e-7f;
    int i = 0;
    int j = 0;
    const int m = n - 1;

    while (i < m && j < n) {
        int maxi = i;
        float maxVal = std::fabs(A[i * n + j]);
        for (int k = i + 1; k < m; ++k) {
            const float val = std::fabs(A[k * n + j]);
            if (val > maxVal) {
                maxVal = val;
                maxi = k;
            }
        }

        if (maxVal < kEps) {
            return false;
        }

        if (i != maxi) {
            for (int k = 0; k < n; ++k) {
                const float aux = A[i * n + k];
                A[i * n + k] = A[maxi * n + k];
                A[maxi * n + k] = aux;
            }
        }

        const float pivot = A[i * n + j];
        for (int k = 0; k < n; ++k) {
            A[i * n + k] /= pivot;
        }

        for (int u = i + 1; u < m; ++u) {
            const float factor = A[u * n + j];
            for (int k = 0; k < n; ++k) {
                A[u * n + k] -= factor * A[i * n + k];
            }
        }

        ++i;
        ++j;
    }

    for (int row = m - 2; row >= 0; --row) {
        for (int col = row + 1; col < n - 1; ++col) {
            A[row * n + m] -= A[row * n + col] * A[col * n + m];
        }
    }

    return true;
}

bool Homography::compute(const float src[4][2],
                         const float dst[4][2],
                         std::array<float, 16>& outMatrix) noexcept {
    float P[8][9] = {
        {-src[0][0], -src[0][1], -1.0f, 0.0f, 0.0f, 0.0f, src[0][0] * dst[0][0], src[0][1] * dst[0][0], -dst[0][0]},
        {0.0f, 0.0f, 0.0f, -src[0][0], -src[0][1], -1.0f, src[0][0] * dst[0][1], src[0][1] * dst[0][1], -dst[0][1]},

        {-src[1][0], -src[1][1], -1.0f, 0.0f, 0.0f, 0.0f, src[1][0] * dst[1][0], src[1][1] * dst[1][0], -dst[1][0]},
        {0.0f, 0.0f, 0.0f, -src[1][0], -src[1][1], -1.0f, src[1][0] * dst[1][1], src[1][1] * dst[1][1], -dst[1][1]},

        {-src[2][0], -src[2][1], -1.0f, 0.0f, 0.0f, 0.0f, src[2][0] * dst[2][0], src[2][1] * dst[2][0], -dst[2][0]},
        {0.0f, 0.0f, 0.0f, -src[2][0], -src[2][1], -1.0f, src[2][0] * dst[2][1], src[2][1] * dst[2][1], -dst[2][1]},

        {-src[3][0], -src[3][1], -1.0f, 0.0f, 0.0f, 0.0f, src[3][0] * dst[3][0], src[3][1] * dst[3][0], -dst[3][0]},
        {0.0f, 0.0f, 0.0f, -src[3][0], -src[3][1], -1.0f, src[3][0] * dst[3][1], src[3][1] * dst[3][1], -dst[3][1]}
    };

    if (!gaussianElimination(&P[0][0], 9)) {
        identity(outMatrix);
        return false;
    }

    // OpenGL ES 2.0 espera matriz 4x4 column-major:
    // col 0: h11, h21, 0, h31
    // col 1: h12, h22, 0, h32
    // col 2:   0,   0, 1,   0
    // col 3: h13, h23, 0,   1
    outMatrix = {
        P[0][8], P[3][8], 0.0f, P[6][8],
        P[1][8], P[4][8], 0.0f, P[7][8],
        0.0f,    0.0f,    1.0f, 0.0f,
        P[2][8], P[5][8], 0.0f, 1.0f
    };

    return true;
}

bool Homography::transformPoint(const std::array<float, 16>& m,
                                float x, float y,
                                float& outX, float& outY) noexcept {
    const float rx = m[0] * x + m[4] * y + m[12];
    const float ry = m[1] * x + m[5] * y + m[13];
    const float rw = m[3] * x + m[7] * y + m[15];
    if (std::fabs(rw) < 1e-7f) {
        return false;
    }
    outX = rx / rw;
    outY = ry / rw;
    return true;
}

} // namespace pimapper
