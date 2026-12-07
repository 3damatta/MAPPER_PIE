#pragma once

#include "../core/Project.h"

#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace pimapper {

constexpr int kProtocolVersion = 1;

// Validação rigorosa de nome de arquivo contra path traversal (../, /, \, NUL, etc.).
bool isSafeFilename(const std::string& name) noexcept;
bool isAllowedVideoExtension(const std::string& name) noexcept;

// Parseia cabeçalho HTTP "Content-Range: bytes start-end/total"
struct ContentRange {
    uint64_t start = 0;
    uint64_t end = 0;
    uint64_t total = 0;
};
bool parseContentRange(const std::string& headerValue, ContentRange& out) noexcept;

// Armazenamento de token de pareamento e lista de dispositivos autorizados
struct AuthorizedDevice {
    std::string id;
    std::string name;
    std::string token;
};

class AuthStore {
public:
    void setPairingToken(std::string token) { pairingToken_ = std::move(token); }
    const std::string& pairingToken() const noexcept { return pairingToken_; }

    bool isAuthorized(const std::string& token) const noexcept;
    void authorizeDevice(const AuthorizedDevice& dev);
    bool revokeDevice(const std::string& deviceId);
    const std::vector<AuthorizedDevice>& devices() const noexcept { return devices_; }

    // Gera URI de pareamento para QR code
    static std::string buildPairingQrUri(const std::string& ssid,
                                         const std::string& password,
                                         const std::string& host,
                                         int port,
                                         const std::string& token);

private:
    std::string pairingToken_;
    std::vector<AuthorizedDevice> devices_;
};

// Ações de reprodução disparadas via WebSocket
enum class PlaybackAction : uint8_t {
    Play,
    Pause,
    Stop,
    Next
};

// Despachante de protocolo WebSocket v1 (thread-safe, independente de socket)
class ProtocolHandler {
public:
    struct Callbacks {
        std::function<void(PlaybackAction)> onPlayback;
        std::function<void()> onProjectMutated;
        std::function<bool(const std::string& name)> onProjectSave;
        std::function<bool(const std::string& name)> onProjectLoad;
    };

    ProtocolHandler(Project& project, std::mutex& projectMutex, Callbacks callbacks = {});

    // Processa uma mensagem JSON do protocolo v1 e retorna o JSON de resposta.
    std::string handleMessage(const std::string& rawJson);

    // Página HTML leve de backup (servida em GET /)
    static const char* backupWebPageHtml() noexcept;

private:
    static std::string makeOk(const std::string& id, const std::string& type, const std::string& dataJson);
    static std::string makeError(const std::string& id, const std::string& code, const std::string& message);

    Project& project_;
    std::mutex& mutex_;
    Callbacks callbacks_;
};

} // namespace pimapper
