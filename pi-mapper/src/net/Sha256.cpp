#include "Sha256.h"

#include <cstdio>
#include <cstring>
#include <fstream>

namespace pimapper {

namespace {

inline uint32_t rotr32(uint32_t x, uint32_t n) noexcept {
    return (x >> n) | (x << (32u - n));
}

inline uint32_t rotl32(uint32_t x, uint32_t n) noexcept {
    return (x << n) | (x >> (32u - n));
}

constexpr uint32_t kSha256K[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
};

} // namespace

Sha256::Sha256() {
    state_[0] = 0x6a09e667u;
    state_[1] = 0xbb67ae85u;
    state_[2] = 0x3c6ef372u;
    state_[3] = 0xa54ff53au;
    state_[4] = 0x510e527fu;
    state_[5] = 0x9b05688cu;
    state_[6] = 0x1f83d9abu;
    state_[7] = 0x5be0cd19u;
}

void Sha256::transform(const uint8_t block[64]) noexcept {
    uint32_t w[64];
    for (int i = 0; i < 16; ++i) {
        w[i] = (static_cast<uint32_t>(block[i * 4]) << 24) |
               (static_cast<uint32_t>(block[i * 4 + 1]) << 16) |
               (static_cast<uint32_t>(block[i * 4 + 2]) << 8) |
               (static_cast<uint32_t>(block[i * 4 + 3]));
    }
    for (int i = 16; i < 64; ++i) {
        const uint32_t s0 = rotr32(w[i - 15], 7) ^ rotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
        const uint32_t s1 = rotr32(w[i - 2], 17) ^ rotr32(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }

    uint32_t a = state_[0], b = state_[1], c = state_[2], d = state_[3];
    uint32_t e = state_[4], f = state_[5], g = state_[6], h = state_[7];

    for (int i = 0; i < 64; ++i) {
        const uint32_t S1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
        const uint32_t ch = (e & f) ^ ((~e) & g);
        const uint32_t temp1 = h + S1 + ch + kSha256K[i] + w[i];
        const uint32_t S0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
        const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        const uint32_t temp2 = S0 + maj;

        h = g; g = f; f = e; e = d + temp1;
        d = c; c = b; b = a; a = temp1 + temp2;
    }

    state_[0] += a; state_[1] += b; state_[2] += c; state_[3] += d;
    state_[4] += e; state_[5] += f; state_[6] += g; state_[7] += h;
}

void Sha256::update(const uint8_t* data, size_t len) noexcept {
    for (size_t i = 0; i < len; ++i) {
        buffer_[bufferLen_++] = data[i];
        if (bufferLen_ == 64) {
            transform(buffer_);
            bitLen_ += 512;
            bufferLen_ = 0;
        }
    }
}

void Sha256::update(const std::string& s) noexcept {
    update(reinterpret_cast<const uint8_t*>(s.data()), s.size());
}

std::array<uint8_t, 32> Sha256::finalize() noexcept {
    const uint64_t totalBits = bitLen_ + static_cast<uint64_t>(bufferLen_) * 8u;
    buffer_[bufferLen_++] = 0x80u;
    if (bufferLen_ > 56) {
        while (bufferLen_ < 64) buffer_[bufferLen_++] = 0;
        transform(buffer_);
        bufferLen_ = 0;
    }
    while (bufferLen_ < 56) buffer_[bufferLen_++] = 0;
    for (int i = 7; i >= 0; --i) {
        buffer_[bufferLen_++] = static_cast<uint8_t>((totalBits >> (i * 8)) & 0xffu);
    }
    transform(buffer_);

    std::array<uint8_t, 32> out{};
    for (int i = 0; i < 8; ++i) {
        out[static_cast<size_t>(i * 4)]     = static_cast<uint8_t>((state_[i] >> 24) & 0xffu);
        out[static_cast<size_t>(i * 4 + 1)] = static_cast<uint8_t>((state_[i] >> 16) & 0xffu);
        out[static_cast<size_t>(i * 4 + 2)] = static_cast<uint8_t>((state_[i] >> 8) & 0xffu);
        out[static_cast<size_t>(i * 4 + 3)] = static_cast<uint8_t>(state_[i] & 0xffu);
    }
    return out;
}

std::string Sha256::finalizeHex() {
    const auto d = finalize();
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out(64, '0');
    for (size_t i = 0; i < 32; ++i) {
        out[i * 2]     = kHex[(d[i] >> 4) & 0x0f];
        out[i * 2 + 1] = kHex[d[i] & 0x0f];
    }
    return out;
}

std::string Sha256::hashHex(const uint8_t* data, size_t len) {
    Sha256 h;
    h.update(data, len);
    return h.finalizeHex();
}

std::string Sha256::hashHex(const std::string& s) {
    return hashHex(reinterpret_cast<const uint8_t*>(s.data()), s.size());
}

bool Sha256::hashFileHex(const std::string& filePath, std::string& outHex) {
    std::ifstream in(filePath, std::ios::binary);
    if (!in) return false;
    Sha256 h;
    uint8_t buf[16384];
    while (in.good()) {
        in.read(reinterpret_cast<char*>(buf), sizeof(buf));
        const std::streamsize n = in.gcount();
        if (n > 0) h.update(buf, static_cast<size_t>(n));
    }
    outHex = h.finalizeHex();
    return true;
}

std::array<uint8_t, 20> sha1Digest(const uint8_t* data, size_t len) noexcept {
    uint32_t h0 = 0x67452301u;
    uint32_t h1 = 0xefcdab89u;
    uint32_t h2 = 0x98badcfeu;
    uint32_t h3 = 0x10325476u;
    uint32_t h4 = 0xc3d2e1f0u;

    const uint64_t totalBits = static_cast<uint64_t>(len) * 8u;
    const size_t paddedLen = ((len + 9 + 63) / 64) * 64;

    uint8_t block[64];
    for (size_t offset = 0; offset < paddedLen; offset += 64) {
        std::memset(block, 0, sizeof(block));
        for (size_t i = 0; i < 64; ++i) {
            const size_t idx = offset + i;
            if (idx < len) block[i] = data[idx];
            else if (idx == len) block[i] = 0x80u;
        }
        if (offset + 64 == paddedLen) {
            for (int i = 0; i < 8; ++i) {
                block[56 + i] = static_cast<uint8_t>((totalBits >> ((7 - i) * 8)) & 0xffu);
            }
        }

        uint32_t w[80];
        for (int i = 0; i < 16; ++i) {
            w[i] = (static_cast<uint32_t>(block[i * 4]) << 24) |
                   (static_cast<uint32_t>(block[i * 4 + 1]) << 16) |
                   (static_cast<uint32_t>(block[i * 4 + 2]) << 8) |
                   static_cast<uint32_t>(block[i * 4 + 3]);
        }
        for (int i = 16; i < 80; ++i) {
            w[i] = rotl32(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        }

        uint32_t a = h0, b = h1, c = h2, d = h3, e = h4;
        for (int i = 0; i < 80; ++i) {
            uint32_t f = 0, k = 0;
            if (i < 20)      { f = (b & c) | ((~b) & d); k = 0x5a827999u; }
            else if (i < 40) { f = b ^ c ^ d;            k = 0x6ed9eba1u; }
            else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8f1bbcdcu; }
            else             { f = b ^ c ^ d;            k = 0xca62c1d6u; }

            const uint32_t temp = rotl32(a, 5) + f + e + k + w[i];
            e = d; d = c; c = rotl32(b, 30); b = a; a = temp;
        }
        h0 += a; h1 += b; h2 += c; h3 += d; h4 += e;
    }

    const uint32_t hs[5] = {h0, h1, h2, h3, h4};
    std::array<uint8_t, 20> out{};
    for (int i = 0; i < 5; ++i) {
        out[static_cast<size_t>(i * 4)]     = static_cast<uint8_t>((hs[i] >> 24) & 0xffu);
        out[static_cast<size_t>(i * 4 + 1)] = static_cast<uint8_t>((hs[i] >> 16) & 0xffu);
        out[static_cast<size_t>(i * 4 + 2)] = static_cast<uint8_t>((hs[i] >> 8) & 0xffu);
        out[static_cast<size_t>(i * 4 + 3)] = static_cast<uint8_t>(hs[i] & 0xffu);
    }
    return out;
}

std::string base64Encode(const uint8_t* data, size_t len) {
    static constexpr char kTab[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((len + 2) / 3) * 4);
    for (size_t i = 0; i < len; i += 3) {
        const uint32_t a = data[i];
        const uint32_t b = (i + 1 < len) ? data[i + 1] : 0;
        const uint32_t c = (i + 2 < len) ? data[i + 2] : 0;
        const uint32_t triple = (a << 16) | (b << 8) | c;
        out += kTab[(triple >> 18) & 0x3f];
        out += kTab[(triple >> 12) & 0x3f];
        out += (i + 1 < len) ? kTab[(triple >> 6) & 0x3f] : '=';
        out += (i + 2 < len) ? kTab[triple & 0x3f] : '=';
    }
    return out;
}

std::string computeWebSocketAcceptKey(const std::string& clientKey) {
    const std::string combined = clientKey + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
    const auto digest = sha1Digest(reinterpret_cast<const uint8_t*>(combined.data()), combined.size());
    return base64Encode(digest.data(), digest.size());
}

} // namespace pimapper
