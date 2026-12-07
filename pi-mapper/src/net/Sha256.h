#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace pimapper {

// Implementação enxuta e sem dependências externas (sem OpenSSL) de SHA-256,
// SHA-1 (apenas para handshake RFC 6455 do WebSocket) e Base64.
class Sha256 {
public:
    Sha256();
    void update(const uint8_t* data, size_t len) noexcept;
    void update(const std::string& s) noexcept;
    std::array<uint8_t, 32> finalize() noexcept;
    std::string finalizeHex();

    static std::string hashHex(const uint8_t* data, size_t len);
    static std::string hashHex(const std::string& s);
    static bool hashFileHex(const std::string& filePath, std::string& outHex);

private:
    void transform(const uint8_t block[64]) noexcept;

    uint32_t state_[8];
    uint64_t bitLen_ = 0;
    uint8_t buffer_[64]{};
    size_t bufferLen_ = 0;
};

// Utilitários para handshake RFC 6455 (Sec-WebSocket-Accept)
std::array<uint8_t, 20> sha1Digest(const uint8_t* data, size_t len) noexcept;
std::string base64Encode(const uint8_t* data, size_t len);
std::string computeWebSocketAcceptKey(const std::string& clientKey);

} // namespace pimapper
