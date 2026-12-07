#include "HttpWsServer.h"
#include "Sha256.h"

#include <arpa/inet.h>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fstream>
#include <netinet/in.h>
#include <poll.h>
#include <sstream>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

namespace pimapper {

namespace {

std::string toLower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string getHeader(const std::string& headersRaw, const std::string& name) {
    const std::string needle = toLower(name) + ":";
    std::istringstream iss(headersRaw);
    std::string line;
    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::string low = toLower(line);
        if (low.compare(0, needle.size(), needle) == 0) {
            size_t pos = needle.size();
            while (pos < line.size() && (line[pos] == ' ' || line[pos] == '\t')) ++pos;
            return line.substr(pos);
        }
    }
    return {};
}

std::string getQueryParam(const std::string& query, const std::string& key) {
    const std::string pat = key + "=";
    size_t pos = 0;
    while (pos < query.size()) {
        size_t amp = query.find('&', pos);
        if (amp == std::string::npos) amp = query.size();
        if (query.compare(pos, pat.size(), pat) == 0) {
            return query.substr(pos + pat.size(), amp - (pos + pat.size()));
        }
        pos = amp + 1;
    }
    return {};
}

bool sendAll(int fd, const void* data, size_t len) {
    const auto* p = static_cast<const uint8_t*>(data);
    size_t sent = 0;
    while (sent < len) {
        const ssize_t n = ::send(fd, p + sent, len - sent, MSG_NOSIGNAL);
        if (n <= 0) return false;
        sent += static_cast<size_t>(n);
    }
    return true;
}

bool recvExact(int fd, uint8_t* dst, size_t len) {
    size_t got = 0;
    while (got < len) {
        const ssize_t n = ::recv(fd, dst + got, len - got, 0);
        if (n <= 0) return false;
        got += static_cast<size_t>(n);
    }
    return true;
}

bool sendWsFrame(int fd, uint8_t opcode, const std::string& payload) {
    std::vector<uint8_t> frame;
    frame.reserve(payload.size() + 10);
    frame.push_back(static_cast<uint8_t>(0x80u | (opcode & 0x0fu)));
    const size_t len = payload.size();
    if (len < 126) {
        frame.push_back(static_cast<uint8_t>(len));
    } else if (len <= 0xffffu) {
        frame.push_back(126);
        frame.push_back(static_cast<uint8_t>((len >> 8) & 0xffu));
        frame.push_back(static_cast<uint8_t>(len & 0xffu));
    } else {
        frame.push_back(127);
        for (int i = 7; i >= 0; --i) {
            frame.push_back(static_cast<uint8_t>((static_cast<uint64_t>(len) >> (i * 8)) & 0xffu));
        }
    }
    frame.insert(frame.end(), payload.begin(), payload.end());
    return sendAll(fd, frame.data(), frame.size());
}

uint64_t freeDiskBytesAt(const std::string& path) {
    struct statvfs st{};
    if (statvfs(path.c_str(), &st) != 0) return 0;
    return static_cast<uint64_t>(st.f_bavail) * static_cast<uint64_t>(st.f_frsize);
}

double readSocTempC() {
    std::ifstream in("/sys/class/thermal/thermal_zone0/temp");
    double milli = 0.0;
    if (in >> milli) return milli / 1000.0;
    return 0.0;
}

uint64_t readRamUsedMb() {
    std::ifstream in("/proc/meminfo");
    std::string key;
    uint64_t val = 0, totalKb = 0, availKb = 0;
    std::string unit;
    while (in >> key >> val >> unit) {
        if (key == "MemTotal:") totalKb = val;
        else if (key == "MemAvailable:") availKb = val;
    }
    return totalKb > availKb ? (totalKb - availKb) / 1024 : 0;
}

} // namespace

HttpWsServer::HttpWsServer(ServerConfig cfg,
                           AuthStore& auth,
                           ProtocolHandler& protocol,
                           TelemetryProvider telemetry)
    : cfg_(std::move(cfg)), auth_(auth), protocol_(protocol), telemetry_(std::move(telemetry)) {}

HttpWsServer::~HttpWsServer() {
    stop();
}

bool HttpWsServer::start() {
    listenFd_ = ::socket(AF_INET, SOCK_STREAM, 0);
    if (listenFd_ < 0) return false;

    int yes = 1;
    ::setsockopt(listenFd_, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<uint16_t>(cfg_.port));
    if (cfg_.bindIp.empty() || cfg_.bindIp == "0.0.0.0") {
        addr.sin_addr.s_addr = INADDR_ANY;
    } else if (::inet_pton(AF_INET, cfg_.bindIp.c_str(), &addr.sin_addr) != 1) {
        ::close(listenFd_);
        listenFd_ = -1;
        return false;
    }

    if (::bind(listenFd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
        // Fallback para INADDR_ANY caso o IP 192.168.4.1 ainda não esteja atribuído
        addr.sin_addr.s_addr = INADDR_ANY;
        if (::bind(listenFd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
            ::close(listenFd_);
            listenFd_ = -1;
            return false;
        }
    }

    if (::listen(listenFd_, 16) < 0) {
        ::close(listenFd_);
        listenFd_ = -1;
        return false;
    }

    running_.store(true);
    serverThread_ = std::thread(&HttpWsServer::acceptLoop, this);
    std::fprintf(stderr, "[NET] Servidor HTTP/WS ativo em %s:%d\n", cfg_.bindIp.c_str(), cfg_.port);
    return true;
}

void HttpWsServer::stop() {
    running_.store(false);
    if (listenFd_ >= 0) {
        ::shutdown(listenFd_, SHUT_RDWR);
        ::close(listenFd_);
        listenFd_ = -1;
    }
    if (serverThread_.joinable()) {
        serverThread_.join();
    }
}

void HttpWsServer::acceptLoop() {
    while (running_.load(std::memory_order_relaxed)) {
        pollfd pfd{listenFd_, POLLIN, 0};
        const int r = ::poll(&pfd, 1, 500);
        if (r <= 0) continue;

        sockaddr_in cli{};
        socklen_t cliLen = sizeof(cli);
        int clientFd = ::accept(listenFd_, reinterpret_cast<sockaddr*>(&cli), &cliLen);
        if (clientFd < 0) continue;

        // Timeout de leitura/escrita para evitar sockets pendurados
        timeval tv{15, 0};
        ::setsockopt(clientFd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        ::setsockopt(clientFd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

        std::thread(&HttpWsServer::handleClient, this, clientFd).detach();
    }
}

bool HttpWsServer::checkAuth(const std::string& headersRaw, const std::string& query) const {
    const std::string authHdr = getHeader(headersRaw, "Authorization");
    if (authHdr.compare(0, 7, "Bearer ") == 0) {
        return auth_.isAuthorized(authHdr.substr(7));
    }
    const std::string tokParam = getQueryParam(query, "token");
    if (!tokParam.empty()) {
        return auth_.isAuthorized(tokParam);
    }
    return false;
}

void HttpWsServer::sendHttpResponse(int fd, int status, const char* statusText,
                                    const char* contentType, const std::string& body,
                                    const std::string& origin) const {
    std::ostringstream os;
    os << "HTTP/1.1 " << status << " " << statusText << "\r\n"
       << "Content-Type: " << contentType << "\r\n"
       << "Content-Length: " << body.size() << "\r\n"
       << "Connection: close\r\n"
       << "X-Content-Type-Options: nosniff\r\n";

    // CORS estritamente fechado à rede local do hotspot
    if (origin == "http://192.168.4.1:8080" || origin == "http://pimapper.local:8080") {
        os << "Access-Control-Allow-Origin: " << origin << "\r\n"
           << "Access-Control-Allow-Headers: Authorization, Content-Type, Content-Range, X-Content-SHA256\r\n"
           << "Access-Control-Allow-Methods: GET, POST, PUT, DELETE, OPTIONS\r\n";
    }
    os << "\r\n";
    const std::string hdr = os.str();
    sendAll(fd, hdr.data(), hdr.size());
    if (!body.empty()) sendAll(fd, body.data(), body.size());
}

void HttpWsServer::handleClient(int fd) {
    std::string req;
    char buf[4096];
    size_t headerEnd = std::string::npos;

    while (headerEnd == std::string::npos && req.size() < 65536) {
        const ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
        if (n <= 0) {
            ::close(fd);
            return;
        }
        req.append(buf, static_cast<size_t>(n));
        headerEnd = req.find("\r\n\r\n");
    }

    if (headerEnd == std::string::npos) {
        ::close(fd);
        return;
    }

    const std::string headersRaw = req.substr(0, headerEnd);
    const std::string initialBody = req.substr(headerEnd + 4);

    std::istringstream firstLineStream(headersRaw);
    std::string method, target, httpVer;
    firstLineStream >> method >> target >> httpVer;

    std::string path = target;
    std::string query;
    const size_t qPos = target.find('?');
    if (qPos != std::string::npos) {
        path = target.substr(0, qPos);
        query = target.substr(qPos + 1);
    }

    // Upgrade WebSocket (/ws)
    if (path == "/ws" && toLower(getHeader(headersRaw, "Upgrade")) == "websocket") {
        if (!checkAuth(headersRaw, query)) {
            sendHttpResponse(fd, 401, "Unauthorized", "application/json", "{\"error\":\"UNAUTHORIZED\"}");
            ::close(fd);
            return;
        }
        const std::string wsKey = getHeader(headersRaw, "Sec-WebSocket-Key");
        handleWebSocket(fd, wsKey);
        ::close(fd);
        return;
    }

    handleHttp(fd, method, target, headersRaw, initialBody);
    ::close(fd);
}

void HttpWsServer::handleWebSocket(int fd, const std::string& wsKey) {
    const std::string acceptKey = computeWebSocketAcceptKey(wsKey);
    std::ostringstream hs;
    hs << "HTTP/1.1 101 Switching Protocols\r\n"
       << "Upgrade: websocket\r\n"
       << "Connection: Upgrade\r\n"
       << "Sec-WebSocket-Accept: " << acceptKey << "\r\n\r\n";
    const std::string hsStr = hs.str();
    if (!sendAll(fd, hsStr.data(), hsStr.size())) return;

    // Timeout maior para conexões persistentes com heartbeat
    timeval tv{30, 0};
    ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    while (running_.load(std::memory_order_relaxed)) {
        uint8_t hdr[2];
        if (!recvExact(fd, hdr, 2)) break;

        const uint8_t opcode = hdr[0] & 0x0fu;
        const bool masked = (hdr[1] & 0x80u) != 0;
        uint64_t payloadLen = hdr[1] & 0x7fu;

        if (payloadLen == 126) {
            uint8_t ext[2];
            if (!recvExact(fd, ext, 2)) break;
            payloadLen = (static_cast<uint64_t>(ext[0]) << 8) | ext[1];
        } else if (payloadLen == 127) {
            uint8_t ext[8];
            if (!recvExact(fd, ext, 8)) break;
            payloadLen = 0;
            for (int i = 0; i < 8; ++i) payloadLen = (payloadLen << 8) | ext[i];
        }

        if (payloadLen > 1024 * 1024) break; // Limite defensivo 1 MB por frame WS

        uint8_t maskKey[4]{};
        if (masked && !recvExact(fd, maskKey, 4)) break;

        std::string payload(static_cast<size_t>(payloadLen), '\0');
        if (payloadLen > 0 && !recvExact(fd, reinterpret_cast<uint8_t*>(&payload[0]), static_cast<size_t>(payloadLen))) {
            break;
        }
        if (masked) {
            for (size_t i = 0; i < payload.size(); ++i) {
                payload[i] = static_cast<char>(static_cast<uint8_t>(payload[i]) ^ maskKey[i % 4]);
            }
        }

        if (opcode == 0x8) { // Close
            sendWsFrame(fd, 0x8, "");
            break;
        } else if (opcode == 0x9) { // Ping -> Pong
            sendWsFrame(fd, 0xA, payload);
        } else if (opcode == 0x1) { // Text JSON
            const std::string reply = protocol_.handleMessage(payload);
            if (!sendWsFrame(fd, 0x1, reply)) break;
        }
    }
}

void HttpWsServer::handleHttp(int fd,
                              const std::string& method,
                              const std::string& target,
                              const std::string& headersRaw,
                              const std::string& initialBody) {
    const std::string origin = getHeader(headersRaw, "Origin");
    std::string path = target;
    std::string query;
    const size_t qPos = target.find('?');
    if (qPos != std::string::npos) {
        path = target.substr(0, qPos);
        query = target.substr(qPos + 1);
    }

    if (method == "OPTIONS") {
        sendHttpResponse(fd, 204, "No Content", "text/plain", "", origin);
        return;
    }

    // Página web de backup (sem auth — o formulário pede o token)
    if (method == "GET" && path == "/") {
        sendHttpResponse(fd, 200, "OK", "text/html; charset=utf-8",
                         ProtocolHandler::backupWebPageHtml(), origin);
        return;
    }

    if (method == "GET" && path == "/api/health") {
        sendHttpResponse(fd, 200, "OK", "application/json", "{\"ok\":true,\"v\":1}", origin);
        return;
    }

    // Todos os demais endpoints exigem Bearer token
    if (!checkAuth(headersRaw, query)) {
        sendHttpResponse(fd, 401, "Unauthorized", "application/json",
                         "{\"ok\":false,\"error\":\"UNAUTHORIZED\"}", origin);
        return;
    }

    if (method == "GET" && path == "/api/status") {
        sendHttpResponse(fd, 200, "OK", "application/json", buildStatusJson(), origin);
        return;
    }

    if (method == "GET" && path == "/api/videos") {
        sendHttpResponse(fd, 200, "OK", "application/json", listDirJson(cfg_.mediaDir), origin);
        return;
    }

    if (method == "PUT" && path.compare(0, 12, "/api/videos/") == 0) {
        const std::string filename = path.substr(12);
        handleVideoUpload(fd, filename, headersRaw, initialBody, origin);
        return;
    }

    if (method == "DELETE" && path.compare(0, 12, "/api/videos/") == 0) {
        const std::string filename = path.substr(12);
        if (!isSafeFilename(filename)) {
            sendHttpResponse(fd, 400, "Bad Request", "application/json", "{\"error\":\"INVALID_FILENAME\"}", origin);
            return;
        }
        const std::string full = cfg_.mediaDir + "/" + filename;
        if (::unlink(full.c_str()) != 0) {
            sendHttpResponse(fd, 404, "Not Found", "application/json", "{\"error\":\"NOT_FOUND\"}", origin);
            return;
        }
        sendHttpResponse(fd, 200, "OK", "application/json", "{\"ok\":true}", origin);
        return;
    }

    if (method == "GET" && path == "/api/projects") {
        sendHttpResponse(fd, 200, "OK", "application/json", listDirJson(cfg_.projectsDir), origin);
        return;
    }

    if (method == "POST" && path == "/api/system/restart-app") {
        sendHttpResponse(fd, 202, "Accepted", "application/json", "{\"ok\":true,\"action\":\"restart-app\"}", origin);
        std::thread([] { ::sleep(1); ::exit(0); }).detach(); // systemd reinicia automaticamente
        return;
    }

    if (method == "POST" && path == "/api/system/reboot") {
        sendHttpResponse(fd, 202, "Accepted", "application/json", "{\"ok\":true,\"action\":\"reboot\"}", origin);
        std::thread([] { ::sleep(1); std::system("sudo /sbin/reboot"); }).detach();
        return;
    }

    if (method == "POST" && path == "/api/system/shutdown") {
        sendHttpResponse(fd, 202, "Accepted", "application/json", "{\"ok\":true,\"action\":\"shutdown\"}", origin);
        std::thread([] { ::sleep(1); std::system("sudo /sbin/shutdown -h now"); }).detach();
        return;
    }

    sendHttpResponse(fd, 404, "Not Found", "application/json", "{\"error\":\"NOT_FOUND\"}", origin);
}

void HttpWsServer::handleVideoUpload(int fd,
                                     const std::string& filename,
                                     const std::string& headersRaw,
                                     const std::string& initialBody,
                                     const std::string& origin) {
    if (!isSafeFilename(filename) || !isAllowedVideoExtension(filename)) {
        sendHttpResponse(fd, 400, "Bad Request", "application/json",
                         "{\"ok\":false,\"error\":\"INVALID_FILENAME_OR_EXT\"}", origin);
        return;
    }

    const uint64_t contentLen = std::strtoull(getHeader(headersRaw, "Content-Length").c_str(), nullptr, 10);
    ContentRange range{};
    const std::string rangeHdr = getHeader(headersRaw, "Content-Range");
    const bool hasRange = !rangeHdr.empty();

    if (hasRange) {
        if (!parseContentRange(rangeHdr, range)) {
            sendHttpResponse(fd, 400, "Bad Request", "application/json",
                             "{\"ok\":false,\"error\":\"INVALID_CONTENT_RANGE\"}", origin);
            return;
        }
    } else {
        range.start = 0;
        range.end = contentLen > 0 ? contentLen - 1 : 0;
        range.total = contentLen;
    }

    if (range.total == 0 || range.total > cfg_.maxUploadBytes) {
        sendHttpResponse(fd, 413, "Payload Too Large", "application/json",
                         "{\"ok\":false,\"error\":\"FILE_TOO_LARGE\"}", origin);
        return;
    }

    // Verifica espaço livre (exige margem de segurança de 64 MB extras)
    const uint64_t freeBytes = freeDiskBytesAt(cfg_.mediaDir);
    if (freeBytes < range.total + (64ULL * 1024ULL * 1024ULL)) {
        sendHttpResponse(fd, 507, "Insufficient Storage", "application/json",
                         "{\"ok\":false,\"error\":\"INSUFFICIENT_STORAGE\"}", origin);
        return;
    }

    const std::string partPath = cfg_.mediaDir + "/." + filename + ".part";
    const std::string finalPath = cfg_.mediaDir + "/" + filename;

    std::fstream out(partPath, std::ios::binary | std::ios::in | std::ios::out);
    if (!out.is_open()) {
        out.open(partPath, std::ios::binary | std::ios::out | std::ios::trunc);
    }
    if (!out.is_open()) {
        sendHttpResponse(fd, 500, "Internal Server Error", "application/json",
                         "{\"ok\":false,\"error\":\"IO_ERROR\"}", origin);
        return;
    }

    out.seekp(static_cast<std::streamoff>(range.start));
    uint64_t written = 0;
    const uint64_t toWrite = contentLen;

    if (!initialBody.empty()) {
        const size_t take = static_cast<size_t>(std::min<uint64_t>(initialBody.size(), toWrite));
        out.write(initialBody.data(), static_cast<std::streamsize>(take));
        written += take;
    }

    char buf[16384];
    while (written < toWrite) {
        const size_t want = static_cast<size_t>(std::min<uint64_t>(sizeof(buf), toWrite - written));
        const ssize_t n = ::recv(fd, buf, want, 0);
        if (n <= 0) {
            out.flush();
            sendHttpResponse(fd, 408, "Request Timeout", "application/json",
                             "{\"ok\":false,\"error\":\"UPLOAD_INTERRUPTED\",\"received\":" +
                             std::to_string(range.start + written) + "}", origin);
            return;
        }
        out.write(buf, n);
        written += static_cast<uint64_t>(n);
    }
    out.flush();
    out.close();

    const bool isComplete = (range.start + written >= range.total);
    if (!isComplete) {
        sendHttpResponse(fd, 206, "Partial Content", "application/json",
                         "{\"ok\":true,\"complete\":false,\"received\":" +
                         std::to_string(range.start + written) + "}", origin);
        return;
    }

    // Validação opcional/recomendada de SHA-256 no chunk final
    const std::string expectedSha = toLower(getHeader(headersRaw, "X-Content-SHA256"));
    std::string computedSha;
    if (!Sha256::hashFileHex(partPath, computedSha)) {
        sendHttpResponse(fd, 500, "Internal Server Error", "application/json",
                         "{\"ok\":false,\"error\":\"SHA256_READ_ERROR\"}", origin);
        return;
    }
    if (!expectedSha.empty() && expectedSha != computedSha) {
        ::unlink(partPath.c_str());
        sendHttpResponse(fd, 422, "Unprocessable Entity", "application/json",
                         "{\"ok\":false,\"error\":\"CHECKSUM_MISMATCH\",\"computed\":\"" + computedSha + "\"}", origin);
        return;
    }

    // Move atomicamente .part -> arquivo final
    if (std::rename(partPath.c_str(), finalPath.c_str()) != 0) {
        sendHttpResponse(fd, 500, "Internal Server Error", "application/json",
                         "{\"ok\":false,\"error\":\"RENAME_FAILED\"}", origin);
        return;
    }

    sendHttpResponse(fd, 201, "Created", "application/json",
                     "{\"ok\":true,\"complete\":true,\"file\":\"" + filename +
                     "\",\"sha256\":\"" + computedSha + "\"}", origin);
}

std::string HttpWsServer::buildStatusJson() const {
    SystemTelemetry t = telemetry_ ? telemetry_() : SystemTelemetry{};
    if (t.tempCelsius <= 0.0) t.tempCelsius = readSocTempC();
    if (t.freeDiskBytes == 0) t.freeDiskBytes = freeDiskBytesAt(cfg_.mediaDir);
    if (t.ramUsedMb == 0) t.ramUsedMb = readRamUsedMb();

    std::ostringstream os;
    os << "{\"ok\":true,\"v\":1"
       << ",\"cpuPercent\":" << t.cpuPercent
       << ",\"tempCelsius\":" << t.tempCelsius
       << ",\"freeDiskBytes\":" << t.freeDiskBytes
       << ",\"ramUsedMb\":" << t.ramUsedMb
       << ",\"fps\":" << t.fpsCurrent
       << ",\"activeVideo\":\"" << t.activeVideo << "\"}";
    return os.str();
}

std::string HttpWsServer::listDirJson(const std::string& dirPath) const {
    std::ostringstream os;
    os << "{\"ok\":true,\"items\":[";
    DIR* dir = ::opendir(dirPath.c_str());
    bool first = true;
    if (dir) {
        while (dirent* ent = ::readdir(dir)) {
            const std::string name = ent->d_name;
            if (name.empty() || name[0] == '.') continue;
            struct stat st{};
            const std::string full = dirPath + "/" + name;
            if (::stat(full.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) continue;
            if (!first) os << ",";
            first = false;
            os << "{\"name\":\"" << name << "\",\"size\":" << st.st_size
               << ",\"mtime\":" << st.st_mtime << "}";
        }
        ::closedir(dir);
    }
    os << "]}";
    return os.str();
}

} // namespace pimapper
