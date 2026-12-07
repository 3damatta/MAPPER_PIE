#include "Protocol.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <sstream>

namespace pimapper {

namespace {

std::string jsonEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        switch (c) {
            case '\"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default: out += c;
        }
    }
    return out;
}

// Extratores leves de campo JSON para evitar alocações pesadas nas mensagens delta a 30 msg/s
bool extractJsonString(const std::string& json, const std::string& key, std::string& out) {
    const std::string pat = "\"" + key + "\"";
    size_t pos = json.find(pat);
    if (pos == std::string::npos) return false;
    pos = json.find(':', pos + pat.size());
    if (pos == std::string::npos) return false;
    ++pos;
    while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos]))) ++pos;
    if (pos >= json.size() || json[pos] != '\"') return false;
    ++pos;
    out.clear();
    while (pos < json.size()) {
        char c = json[pos++];
        if (c == '\"') return true;
        if (c == '\\' && pos < json.size()) {
            char e = json[pos++];
            if (e == '\"' || e == '\\' || e == '/') out += e;
            else if (e == 'n') out += '\n';
            else if (e == 't') out += '\t';
            else out += e;
        } else {
            out += c;
        }
    }
    return false;
}

bool extractJsonNumber(const std::string& json, const std::string& key, double& out) {
    const std::string pat = "\"" + key + "\"";
    size_t pos = json.find(pat);
    if (pos == std::string::npos) return false;
    pos = json.find(':', pos + pat.size());
    if (pos == std::string::npos) return false;
    ++pos;
    while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos]))) ++pos;
    if (pos >= json.size()) return false;
    char* end = nullptr;
    const double v = std::strtod(json.c_str() + pos, &end);
    if (end == json.c_str() + pos) return false;
    out = v;
    return true;
}

bool extractJsonBool(const std::string& json, const std::string& key, bool& out) {
    const std::string pat = "\"" + key + "\"";
    size_t pos = json.find(pat);
    if (pos == std::string::npos) return false;
    pos = json.find(':', pos + pat.size());
    if (pos == std::string::npos) return false;
    ++pos;
    while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos]))) ++pos;
    if (json.compare(pos, 4, "true") == 0) { out = true; return true; }
    if (json.compare(pos, 5, "false") == 0) { out = false; return true; }
    return false;
}

bool extractJsonSubobject(const std::string& json, const std::string& key, std::string& out) {
    const std::string pat = "\"" + key + "\"";
    size_t pos = json.find(pat);
    if (pos == std::string::npos) return false;
    pos = json.find(':', pos + pat.size());
    if (pos == std::string::npos) return false;
    ++pos;
    while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos]))) ++pos;
    if (pos >= json.size() || (json[pos] != '{' && json[pos] != '[')) return false;
    const char openCh = json[pos];
    const char closeCh = (openCh == '{') ? '}' : ']';
    int depth = 0;
    bool inStr = false;
    const size_t start = pos;
    for (; pos < json.size(); ++pos) {
        const char c = json[pos];
        if (c == '\"' && (pos == 0 || json[pos - 1] != '\\')) inStr = !inStr;
        if (inStr) continue;
        if (c == openCh) ++depth;
        else if (c == closeCh) {
            --depth;
            if (depth == 0) {
                out = json.substr(start, pos - start + 1);
                return true;
            }
        }
    }
    return false;
}

} // namespace

bool isSafeFilename(const std::string& name) noexcept {
    if (name.empty() || name.size() > 128) return false;
    if (name == "." || name == "..") return false;
    if (name.find("..") != std::string::npos) return false;
    for (unsigned char c : name) {
        if (c == '/' || c == '\\' || c == '\0' || c < 0x20) return false;
        const bool ok = std::isalnum(c) || c == '.' || c == '_' || c == '-' || c == ' ';
        if (!ok) return false;
    }
    if (name.front() == '.' || name.back() == '.') return false;
    return true;
}

bool isAllowedVideoExtension(const std::string& name) noexcept {
    const size_t dot = name.rfind('.');
    if (dot == std::string::npos) return false;
    std::string ext = name.substr(dot + 1);
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return ext == "mp4" || ext == "mkv" || ext == "mov" || ext == "m4v" || ext == "h264";
}

bool parseContentRange(const std::string& headerValue, ContentRange& out) noexcept {
    // Formato esperado: "bytes start-end/total"
    unsigned long long s = 0, e = 0, t = 0;
    if (std::sscanf(headerValue.c_str(), "bytes %llu-%llu/%llu", &s, &e, &t) != 3) {
        return false;
    }
    if (s > e || e >= t || t == 0) {
        return false;
    }
    out.start = static_cast<uint64_t>(s);
    out.end = static_cast<uint64_t>(e);
    out.total = static_cast<uint64_t>(t);
    return true;
}

bool AuthStore::isAuthorized(const std::string& token) const noexcept {
    if (token.empty()) return false;
    if (!pairingToken_.empty() && token == pairingToken_) return true;
    for (const auto& d : devices_) {
        if (d.token == token) return true;
    }
    return false;
}

void AuthStore::authorizeDevice(const AuthorizedDevice& dev) {
    for (auto& d : devices_) {
        if (d.id == dev.id) {
            d = dev;
            return;
        }
    }
    devices_.push_back(dev);
}

bool AuthStore::revokeDevice(const std::string& deviceId) {
    const auto oldSize = devices_.size();
    devices_.erase(std::remove_if(devices_.begin(), devices_.end(), [&](const AuthorizedDevice& d) {
        return d.id == deviceId;
    }), devices_.end());
    return devices_.size() != oldSize;
}

std::string AuthStore::buildPairingQrUri(const std::string& ssid,
                                         const std::string& password,
                                         const std::string& host,
                                         int port,
                                         const std::string& token) {
    std::ostringstream os;
    os << "pimapper://connect?ssid=" << ssid
       << "&pass=" << password
       << "&host=" << host
       << "&port=" << port
       << "&token=" << token;
    return os.str();
}

ProtocolHandler::ProtocolHandler(Project& project, std::mutex& projectMutex, Callbacks callbacks)
    : project_(project), mutex_(projectMutex), callbacks_(std::move(callbacks)) {}

std::string ProtocolHandler::makeOk(const std::string& id, const std::string& type, const std::string& dataJson) {
    std::ostringstream os;
    os << "{\"v\":" << kProtocolVersion
       << ",\"id\":\"" << jsonEscape(id)
       << "\",\"ok\":true,\"type\":\"" << jsonEscape(type)
       << "\",\"data\":" << dataJson << "}";
    return os.str();
}

std::string ProtocolHandler::makeError(const std::string& id, const std::string& code, const std::string& message) {
    std::ostringstream os;
    os << "{\"v\":" << kProtocolVersion
       << ",\"id\":\"" << jsonEscape(id)
       << "\",\"ok\":false,\"error\":{\"code\":\"" << jsonEscape(code)
       << "\",\"message\":\"" << jsonEscape(message) << "\"}}";
    return os.str();
}

std::string ProtocolHandler::handleMessage(const std::string& rawJson) {
    double version = 0;
    std::string id;
    std::string type;
    extractJsonString(rawJson, "id", id);

    if (!extractJsonNumber(rawJson, "v", version) || static_cast<int>(version) != kProtocolVersion) {
        return makeError(id, "UNSUPPORTED_VERSION", "Versao de protocolo invalida (esperado v=1)");
    }
    if (!extractJsonString(rawJson, "type", type)) {
        return makeError(id, "INVALID_MESSAGE", "Campo 'type' obrigatorio");
    }

    // Heartbeat (sem lock de projeto)
    if (type == "ping") {
        return makeOk(id, "pong", "{}");
    }

    std::string payload;
    extractJsonSubobject(rawJson, "payload", payload);

    std::lock_guard<std::mutex> lock(mutex_);

    if (type == "get_state") {
        return makeOk(id, "state", project_.toJson());
    }

    if (type == "test_pattern") {
        std::string mode;
        if (!extractJsonString(payload, "mode", mode)) {
            return makeError(id, "INVALID_PAYLOAD", "Campo 'mode' obrigatorio (off|grid|bars)");
        }
        if (mode == "grid") project_.testPattern = TestPatternMode::Grid;
        else if (mode == "bars") project_.testPattern = TestPatternMode::ColorBars;
        else project_.testPattern = TestPatternMode::Off;
        if (callbacks_.onProjectMutated) callbacks_.onProjectMutated();
        return makeOk(id, "test_pattern", "{\"mode\":\"" + jsonEscape(mode) + "\"}");
    }

    if (type == "surface_add") {
        std::string surfId, surfTypeStr;
        if (!extractJsonString(payload, "id", surfId) || surfId.empty()) {
            surfId = "surf_" + std::to_string(project_.surfaces.size() + 1);
        }
        extractJsonString(payload, "surfaceType", surfTypeStr);
        double cols = 2, rows = 2;
        extractJsonNumber(payload, "gridCols", cols);
        extractJsonNumber(payload, "gridRows", rows);

        Surface s = Surface::createDefault(surfId,
                                           surfaceTypeFromString(surfTypeStr),
                                           static_cast<float>(project_.canvasWidth),
                                           static_cast<float>(project_.canvasHeight),
                                           static_cast<int>(cols),
                                           static_cast<int>(rows));
        s.layer = static_cast<int>(project_.surfaces.size());
        project_.surfaces.push_back(std::move(s));
        if (callbacks_.onProjectMutated) callbacks_.onProjectMutated();
        return makeOk(id, "surface_add", "{\"id\":\"" + jsonEscape(surfId) + "\"}");
    }

    if (type == "surface_vertices_delta") {
        // Mensagem delta ultraleve para arraste em tempo real (~30 msg/s):
        // payload: {"id":"q1","index":0,"x":123.4,"y":567.8} (ou u/v para texCoord)
        std::string surfId;
        double idxD = -1, x = 0, y = 0;
        if (!extractJsonString(payload, "id", surfId) || !extractJsonNumber(payload, "index", idxD)) {
            return makeError(id, "INVALID_PAYLOAD", "id e index obrigatorios");
        }
        Surface* s = project_.findSurface(surfId);
        if (!s) return makeError(id, "NOT_FOUND", "Superficie nao encontrada");

        const size_t idx = static_cast<size_t>(idxD);
        bool changed = false;
        if (extractJsonNumber(payload, "x", x) && extractJsonNumber(payload, "y", y)) {
            if (!s->setVertex(idx, {static_cast<float>(x), static_cast<float>(y)})) {
                return makeError(id, "OUT_OF_RANGE", "Indice de vertice fora do limite");
            }
            changed = true;
        }
        double u = 0, v = 0;
        if (extractJsonNumber(payload, "u", u) && extractJsonNumber(payload, "v", v)) {
            if (!s->setTexCoord(idx, {static_cast<float>(u), static_cast<float>(v)})) {
                return makeError(id, "OUT_OF_RANGE", "Indice de texCoord fora do limite");
            }
            changed = true;
        }
        if (changed) {
            s->ensureGeometryReady();
        }
        return makeOk(id, "surface_vertices_delta", "{\"id\":\"" + jsonEscape(surfId) + "\"}");
    }

    if (type == "surface_update") {
        std::string surfId;
        if (!extractJsonString(payload, "id", surfId)) {
            return makeError(id, "INVALID_PAYLOAD", "Campo 'id' obrigatorio");
        }
        Surface* s = project_.findSurface(surfId);
        if (!s) return makeError(id, "NOT_FOUND", "Superficie nao encontrada");

        std::string strVal;
        double numVal = 0;
        bool boolVal = false;
        if (extractJsonString(payload, "name", strVal)) s->name = strVal;
        if (extractJsonString(payload, "sourceType", strVal)) s->sourceType = sourceTypeFromString(strVal);
        if (extractJsonString(payload, "sourcePath", strVal)) {
            if (!strVal.empty() && !isSafeFilename(strVal)) {
                return makeError(id, "INVALID_FILENAME", "Nome de arquivo invalido");
            }
            s->sourcePath = strVal;
        }
        if (extractJsonNumber(payload, "layer", numVal)) {
            s->layer = static_cast<int>(numVal);
            project_.sortByLayer();
        }
        if (extractJsonNumber(payload, "opacity", numVal)) s->opacity = std::clamp(static_cast<float>(numVal), 0.0f, 1.0f);
        if (extractJsonNumber(payload, "brightness", numVal)) s->brightness = std::clamp(static_cast<float>(numVal), 0.0f, 2.0f);
        if (extractJsonNumber(payload, "volume", numVal)) s->volume = std::clamp(static_cast<float>(numVal), 0.0f, 1.0f);
        if (extractJsonBool(payload, "visible", boolVal)) s->visible = boolVal;
        if (extractJsonBool(payload, "loop", boolVal)) s->loop = boolVal;
        if (extractJsonBool(payload, "perspectiveWarp", boolVal)) s->setPerspectiveWarp(boolVal);

        if (callbacks_.onProjectMutated) callbacks_.onProjectMutated();
        return makeOk(id, "surface_update", "{\"id\":\"" + jsonEscape(surfId) + "\"}");
    }

    if (type == "surface_remove") {
        std::string surfId;
        if (!extractJsonString(payload, "id", surfId)) {
            return makeError(id, "INVALID_PAYLOAD", "Campo 'id' obrigatorio");
        }
        const auto oldSize = project_.surfaces.size();
        project_.surfaces.erase(std::remove_if(project_.surfaces.begin(), project_.surfaces.end(),
            [&](const Surface& s) { return s.id == surfId; }), project_.surfaces.end());
        if (project_.surfaces.size() == oldSize) {
            return makeError(id, "NOT_FOUND", "Superficie nao encontrada");
        }
        if (callbacks_.onProjectMutated) callbacks_.onProjectMutated();
        return makeOk(id, "surface_remove", "{\"id\":\"" + jsonEscape(surfId) + "\"}");
    }

    if (type == "playback") {
        std::string action;
        if (!extractJsonString(payload, "action", action)) {
            return makeError(id, "INVALID_PAYLOAD", "Campo 'action' obrigatorio (play|pause|stop|next)");
        }
        PlaybackAction act = PlaybackAction::Play;
        if (action == "pause") act = PlaybackAction::Pause;
        else if (action == "stop") act = PlaybackAction::Stop;
        else if (action == "next") act = PlaybackAction::Next;
        else if (action != "play") return makeError(id, "INVALID_ACTION", "Acao de reproducao invalida");

        if (callbacks_.onPlayback) callbacks_.onPlayback(act);
        return makeOk(id, "playback", "{\"action\":\"" + jsonEscape(action) + "\"}");
    }

    if (type == "project_save") {
        std::string name = project_.name;
        extractJsonString(payload, "name", name);
        if (!isSafeFilename(name)) return makeError(id, "INVALID_FILENAME", "Nome de projeto invalido");
        const bool ok = callbacks_.onProjectSave ? callbacks_.onProjectSave(name) : true;
        if (!ok) return makeError(id, "IO_ERROR", "Falha ao salvar projeto");
        return makeOk(id, "project_save", "{\"name\":\"" + jsonEscape(name) + "\"}");
    }

    if (type == "project_load") {
        std::string name;
        if (!extractJsonString(payload, "name", name) || !isSafeFilename(name)) {
            return makeError(id, "INVALID_FILENAME", "Nome de projeto invalido");
        }
        const bool ok = callbacks_.onProjectLoad ? callbacks_.onProjectLoad(name) : true;
        if (!ok) return makeError(id, "NOT_FOUND", "Projeto nao encontrado");
        return makeOk(id, "project_load", project_.toJson());
    }

    return makeError(id, "UNKNOWN_TYPE", "Tipo de mensagem desconhecido: " + type);
}

const char* ProtocolHandler::backupWebPageHtml() noexcept {
    return R"HTML(<!DOCTYPE html>
<html lang="pt-BR">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>PiMapper — Painel de Backup</title>
<style>
body{font-family:system-ui,sans-serif;background:#111318;color:#e6eaf2;margin:0;padding:16px;max-width:680px;margin:auto}
h1{font-size:1.3rem;margin:0 0 12px;color:#58a6ff}
.card{background:#1b1f27;border:1px solid #2d333f;border-radius:10px;padding:14px;margin-bottom:14px}
input,button{padding:8px 12px;border-radius:6px;border:1px solid #394150;background:#111318;color:#fff;margin:4px 0}
button{background:#238636;border-color:#2ea043;cursor:pointer;font-weight:600}
pre{background:#0d1015;padding:10px;border-radius:6px;overflow:auto;font-size:.85rem}
</style>
</head>
<body>
<h1>PiMapper — Painel de Backup Local</h1>
<div class="card">
  <label>Token de Pareamento:<br><input id="tok" type="password" style="width:95%"></label>
  <button onclick="loadStatus()">Atualizar Status</button>
  <pre id="st">Clique em "Atualizar Status"</pre>
</div>
<div class="card">
  <label>Enviar vídeo H.264 (.mp4/.mkv/.mov):<br><input id="file" type="file" accept="video/*"></label><br>
  <button onclick="uploadVideo()">Enviar Vídeo</button>
  <div id="prog"></div>
</div>
<script>
const headers = () => ({'Authorization':'Bearer '+document.getElementById('tok').value});
async function loadStatus(){
  const r = await fetch('/api/status',{headers:headers()});
  document.getElementById('st').textContent = await r.text();
}
async function uploadVideo(){
  const f = document.getElementById('file').files[0];
  if(!f) return;
  const chunk = 1024*1024;
  let off = 0;
  while(off < f.size){
    const end = Math.min(off+chunk, f.size);
    const slice = f.slice(off, end);
    const r = await fetch('/api/videos/'+encodeURIComponent(f.name), {
      method:'PUT',
      headers:{...headers(),'Content-Range':`bytes ${off}-${end-1}/${f.size}`},
      body:slice
    });
    if(!r.ok){ document.getElementById('prog').textContent='Erro: '+await r.text(); return; }
    off = end;
    document.getElementById('prog').textContent=`Enviado ${Math.round(off*100/f.size)}%`;
  }
  document.getElementById('prog').textContent='Concluído!';
}
</script>
</body>
</html>)HTML";
}

} // namespace pimapper
