#include "Project.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace pimapper {

namespace {

// Escapa string para JSON válido
std::string escapeJson(const std::string& in) {
    std::string out;
    out.reserve(in.size() + 8);
    for (char c : in) {
        switch (c) {
            case '\"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned char>(c));
                    out += buf;
                } else {
                    out += c;
                }
        }
    }
    return out;
}

// Micro-parser JSON recursivo (zero dependências externas, baixo footprint em RAM)
struct JsonValue {
    enum class Kind { Null, Bool, Number, String, Array, Object } kind = Kind::Null;
    bool boolVal = false;
    double numVal = 0.0;
    std::string strVal;
    std::vector<JsonValue> arrVal;
    std::vector<std::pair<std::string, JsonValue>> objVal;

    const JsonValue* get(const std::string& key) const noexcept {
        if (kind != Kind::Object) return nullptr;
        for (const auto& kv : objVal) {
            if (kv.first == key) return &kv.second;
        }
        return nullptr;
    }

    std::string asString(const std::string& def = "") const {
        return kind == Kind::String ? strVal : def;
    }
    double asNumber(double def = 0.0) const noexcept {
        return kind == Kind::Number ? numVal : def;
    }
    int asInt(int def = 0) const noexcept {
        return kind == Kind::Number ? static_cast<int>(numVal) : def;
    }
    float asFloat(float def = 0.0f) const noexcept {
        return kind == Kind::Number ? static_cast<float>(numVal) : def;
    }
    bool asBool(bool def = false) const noexcept {
        return kind == Kind::Bool ? boolVal : def;
    }
};

class JsonParser {
public:
    explicit JsonParser(const std::string& s) : s_(s) {}

    bool parse(JsonValue& out, std::string& err) {
        skipWs();
        if (!parseValue(out, err)) return false;
        skipWs();
        if (pos_ != s_.size()) {
            err = "Caracteres inesperados apos o fim do JSON";
            return false;
        }
        return true;
    }

private:
    const std::string& s_;
    size_t pos_ = 0;

    void skipWs() {
        while (pos_ < s_.size() && std::isspace(static_cast<unsigned char>(s_[pos_]))) {
            ++pos_;
        }
    }

    bool consume(char c) {
        if (pos_ < s_.size() && s_[pos_] == c) {
            ++pos_;
            return true;
        }
        return false;
    }

    bool parseValue(JsonValue& out, std::string& err) {
        skipWs();
        if (pos_ >= s_.size()) {
            err = "Fim inesperado do JSON";
            return false;
        }
        const char c = s_[pos_];
        if (c == '{') return parseObject(out, err);
        if (c == '[') return parseArray(out, err);
        if (c == '\"') {
            out.kind = JsonValue::Kind::String;
            return parseString(out.strVal, err);
        }
        if (c == 't' && s_.compare(pos_, 4, "true") == 0) {
            pos_ += 4;
            out.kind = JsonValue::Kind::Bool;
            out.boolVal = true;
            return true;
        }
        if (c == 'f' && s_.compare(pos_, 5, "false") == 0) {
            pos_ += 5;
            out.kind = JsonValue::Kind::Bool;
            out.boolVal = false;
            return true;
        }
        if (c == 'n' && s_.compare(pos_, 4, "null") == 0) {
            pos_ += 4;
            out.kind = JsonValue::Kind::Null;
            return true;
        }
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) {
            return parseNumber(out, err);
        }
        err = "Token JSON invalido";
        return false;
    }

    bool parseString(std::string& out, std::string& err) {
        if (!consume('\"')) {
            err = "Esperado '\"'";
            return false;
        }
        out.clear();
        while (pos_ < s_.size()) {
            char c = s_[pos_++];
            if (c == '\"') return true;
            if (c == '\\') {
                if (pos_ >= s_.size()) {
                    err = "Escape incompleto em string JSON";
                    return false;
                }
                char e = s_[pos_++];
                switch (e) {
                    case '\"': out += '\"'; break;
                    case '\\': out += '\\'; break;
                    case '/':  out += '/'; break;
                    case 'b':  out += '\b'; break;
                    case 'f':  out += '\f'; break;
                    case 'n':  out += '\n'; break;
                    case 'r':  out += '\r'; break;
                    case 't':  out += '\t'; break;
                    case 'u': {
                        if (pos_ + 4 > s_.size()) {
                            err = "Escape \\u incompleto";
                            return false;
                        }
                        unsigned int code = 0;
                        for (int k = 0; k < 4; ++k) {
                            char h = s_[pos_++];
                            code <<= 4;
                            if (h >= '0' && h <= '9') code |= static_cast<unsigned int>(h - '0');
                            else if (h >= 'a' && h <= 'f') code |= static_cast<unsigned int>(h - 'a' + 10);
                            else if (h >= 'A' && h <= 'F') code |= static_cast<unsigned int>(h - 'A' + 10);
                            else {
                                err = "Hexadecimal invalido em \\u";
                                return false;
                            }
                        }
                        if (code < 0x80) out += static_cast<char>(code);
                        else out += '?';
                        break;
                    }
                    default:
                        err = "Sequencia de escape desconhecida";
                        return false;
                }
            } else {
                out += c;
            }
        }
        err = "String JSON nao terminada";
        return false;
    }

    bool parseNumber(JsonValue& out, std::string& err) {
        const char* start = s_.c_str() + pos_;
        char* end = nullptr;
        const double val = std::strtod(start, &end);
        if (end == start) {
            err = "Numero JSON invalido";
            return false;
        }
        pos_ = static_cast<size_t>(end - s_.c_str());
        out.kind = JsonValue::Kind::Number;
        out.numVal = val;
        return true;
    }

    bool parseArray(JsonValue& out, std::string& err) {
        consume('[');
        out.kind = JsonValue::Kind::Array;
        skipWs();
        if (consume(']')) return true;
        while (true) {
            JsonValue elem;
            if (!parseValue(elem, err)) return false;
            out.arrVal.push_back(std::move(elem));
            skipWs();
            if (consume(']')) return true;
            if (!consume(',')) {
                err = "Esperado ',' ou ']' no array JSON";
                return false;
            }
        }
    }

    bool parseObject(JsonValue& out, std::string& err) {
        consume('{');
        out.kind = JsonValue::Kind::Object;
        skipWs();
        if (consume('}')) return true;
        while (true) {
            skipWs();
            std::string key;
            if (!parseString(key, err)) return false;
            skipWs();
            if (!consume(':')) {
                err = "Esperado ':' apos chave JSON";
                return false;
            }
            JsonValue val;
            if (!parseValue(val, err)) return false;
            out.objVal.emplace_back(std::move(key), std::move(val));
            skipWs();
            if (consume('}')) return true;
            if (!consume(',')) {
                err = "Esperado ',' ou '}' no objeto JSON";
                return false;
            }
        }
    }
};

// Extrai o conteúdo interno da primeira ocorrência de <tag>...</tag> a partir de startPos
bool extractXmlTag(const std::string& xml,
                   const std::string& tag,
                   size_t& cursor,
                   std::string& outBody,
                   std::string* outOpenTagAttrs = nullptr) {
    const std::string openPrefix = "<" + tag;
    const size_t openPos = xml.find(openPrefix, cursor);
    if (openPos == std::string::npos) return false;
    const size_t openEnd = xml.find('>', openPos + openPrefix.size());
    if (openEnd == std::string::npos) return false;
    if (outOpenTagAttrs) {
        *outOpenTagAttrs = xml.substr(openPos + openPrefix.size(), openEnd - (openPos + openPrefix.size()));
    }
    const std::string closeTag = "</" + tag + ">";
    const size_t closePos = xml.find(closeTag, openEnd + 1);
    if (closePos == std::string::npos) return false;
    outBody = xml.substr(openEnd + 1, closePos - (openEnd + 1));
    cursor = closePos + closeTag.size();
    return true;
}

std::string trim(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::string readXmlValue(const std::string& block, const std::string& tag, const std::string& def = "") {
    size_t c = 0;
    std::string body;
    if (extractXmlTag(block, tag, c, body)) {
        return trim(body);
    }
    return def;
}

} // namespace

Surface* Project::findSurface(const std::string& id) noexcept {
    for (auto& s : surfaces) {
        if (s.id == id) return &s;
    }
    return nullptr;
}

const Surface* Project::findSurface(const std::string& id) const noexcept {
    for (const auto& s : surfaces) {
        if (s.id == id) return &s;
    }
    return nullptr;
}

void Project::sortByLayer() {
    std::stable_sort(surfaces.begin(), surfaces.end(), [](const Surface& a, const Surface& b) {
        return a.layer < b.layer;
    });
}

std::string Project::toJson() const {
    std::ostringstream os;
    os << std::fixed << std::setprecision(4);
    os << "{\n";
    os << "  \"version\": " << version << ",\n";
    os << "  \"name\": \"" << escapeJson(name) << "\",\n";
    os << "  \"canvasWidth\": " << canvasWidth << ",\n";
    os << "  \"canvasHeight\": " << canvasHeight << ",\n";
    os << "  \"surfaces\": [\n";

    for (size_t i = 0; i < surfaces.size(); ++i) {
        const Surface& s = surfaces[i];
        os << "    {\n";
        os << "      \"id\": \"" << escapeJson(s.id) << "\",\n";
        os << "      \"name\": \"" << escapeJson(s.name) << "\",\n";
        os << "      \"type\": \"" << surfaceTypeToString(s.type) << "\",\n";
        os << "      \"layer\": " << s.layer << ",\n";
        os << "      \"visible\": " << (s.visible ? "true" : "false") << ",\n";
        os << "      \"opacity\": " << s.opacity << ",\n";
        os << "      \"brightness\": " << s.brightness << ",\n";
        os << "      \"perspectiveWarp\": " << (s.perspectiveWarp ? "true" : "false") << ",\n";
        os << "      \"gridCols\": " << s.gridCols << ",\n";
        os << "      \"gridRows\": " << s.gridRows << ",\n";
        os << "      \"sourceType\": \"" << sourceTypeToString(s.sourceType) << "\",\n";
        os << "      \"sourcePath\": \"" << escapeJson(s.sourcePath) << "\",\n";
        os << "      \"loop\": " << (s.loop ? "true" : "false") << ",\n";
        os << "      \"volume\": " << s.volume << ",\n";

        os << "      \"vertices\": [";
        for (size_t v = 0; v < s.vertices().size(); ++v) {
            if (v > 0) os << ", ";
            os << "{\"x\": " << s.vertices()[v].x << ", \"y\": " << s.vertices()[v].y << "}";
        }
        os << "],\n";

        os << "      \"texCoords\": [";
        for (size_t t = 0; t < s.texCoords().size(); ++t) {
            if (t > 0) os << ", ";
            os << "{\"u\": " << s.texCoords()[t].x << ", \"v\": " << s.texCoords()[t].y << "}";
        }
        os << "]\n";

        os << "    }" << (i + 1 < surfaces.size() ? "," : "") << "\n";
    }

    os << "  ]\n";
    os << "}\n";
    return os.str();
}

bool Project::fromJson(const std::string& jsonText, Project& outProject, std::string* err) {
    JsonValue root;
    std::string parseErr;
    JsonParser parser(jsonText);
    if (!parser.parse(root, parseErr) || root.kind != JsonValue::Kind::Object) {
        if (err) *err = parseErr.empty() ? "Raiz JSON deve ser um objeto" : parseErr;
        return false;
    }

    Project p;
    if (auto* v = root.get("version")) p.version = v->asInt(1);
    if (auto* v = root.get("name")) p.name = v->asString("default");
    if (auto* v = root.get("canvasWidth")) p.canvasWidth = std::max(16, v->asInt(1280));
    if (auto* v = root.get("canvasHeight")) p.canvasHeight = std::max(16, v->asInt(720));

    if (auto* arr = root.get("surfaces"); arr && arr->kind == JsonValue::Kind::Array) {
        int idx = 0;
        for (const auto& item : arr->arrVal) {
            if (item.kind != JsonValue::Kind::Object) continue;
            Surface s;
            s.id = item.get("id") ? item.get("id")->asString("surf_" + std::to_string(idx))
                                  : ("surf_" + std::to_string(idx));
            s.name = item.get("name") ? item.get("name")->asString(s.id) : s.id;
            if (auto* v = item.get("type")) s.type = surfaceTypeFromString(v->asString("quad"));
            if (auto* v = item.get("layer")) s.layer = v->asInt(idx);
            if (auto* v = item.get("visible")) s.visible = v->asBool(true);
            if (auto* v = item.get("opacity")) s.opacity = std::clamp(v->asFloat(1.0f), 0.0f, 1.0f);
            if (auto* v = item.get("brightness")) s.brightness = std::clamp(v->asFloat(1.0f), 0.0f, 2.0f);
            if (auto* v = item.get("perspectiveWarp")) s.perspectiveWarp = v->asBool(true);
            if (auto* v = item.get("gridCols")) s.gridCols = std::max(1, v->asInt(2));
            if (auto* v = item.get("gridRows")) s.gridRows = std::max(1, v->asInt(2));
            if (auto* v = item.get("sourceType")) s.sourceType = sourceTypeFromString(v->asString("none"));
            if (auto* v = item.get("sourcePath")) s.sourcePath = v->asString("");
            if (auto* v = item.get("loop")) s.loop = v->asBool(true);
            if (auto* v = item.get("volume")) s.volume = std::clamp(v->asFloat(1.0f), 0.0f, 1.0f);

            std::vector<Vec2> verts;
            if (auto* va = item.get("vertices"); va && va->kind == JsonValue::Kind::Array) {
                for (const auto& pt : va->arrVal) {
                    const float x = pt.get("x") ? pt.get("x")->asFloat(0.0f) : 0.0f;
                    const float y = pt.get("y") ? pt.get("y")->asFloat(0.0f) : 0.0f;
                    verts.push_back({x, y});
                }
            }
            std::vector<Vec2> uvs;
            if (auto* ta = item.get("texCoords"); ta && ta->kind == JsonValue::Kind::Array) {
                for (const auto& pt : ta->arrVal) {
                    const float u = pt.get("u") ? pt.get("u")->asFloat(0.0f)
                                  : (pt.get("x") ? pt.get("x")->asFloat(0.0f) : 0.0f);
                    const float v = pt.get("v") ? pt.get("v")->asFloat(0.0f)
                                  : (pt.get("y") ? pt.get("y")->asFloat(0.0f) : 0.0f);
                    uvs.push_back({u, v});
                }
            }

            s.setVertices(std::move(verts));
            s.setTexCoords(std::move(uvs));
            s.ensureGeometryReady();
            p.surfaces.push_back(std::move(s));
            ++idx;
        }
    }

    p.sortByLayer();
    outProject = std::move(p);
    return true;
}

bool Project::fromLegacyXml(const std::string& xmlText, Project& outProject, std::string* err) {
    size_t rootCursor = 0;
    std::string surfacesBlock;
    if (!extractXmlTag(xmlText, "surfaces", rootCursor, surfacesBlock)) {
        if (err) *err = "Tag <surfaces> nao encontrada no XML legado";
        return false;
    }

    Project p;
    p.name = "imported_xml";
    size_t surfCursor = 0;
    std::string surfBody;
    std::string surfAttrs;
    int idx = 0;

    while (extractXmlTag(surfacesBlock, "surface", surfCursor, surfBody, &surfAttrs)) {
        Surface s;
        s.id = "xml_surf_" + std::to_string(idx);
        s.name = s.id;
        s.layer = idx;

        // Atributo type="..."
        const size_t typePos = surfAttrs.find("type=\"");
        if (typePos != std::string::npos) {
            const size_t endQuote = surfAttrs.find('\"', typePos + 6);
            if (endQuote != std::string::npos) {
                s.type = surfaceTypeFromString(surfAttrs.substr(typePos + 6, endQuote - (typePos + 6)));
            }
        }

        // <source>
        size_t srcCursor = 0;
        std::string srcBlock;
        if (extractXmlTag(surfBody, "source", srcCursor, srcBlock)) {
            s.sourceType = sourceTypeFromString(readXmlValue(srcBlock, "source-type", "none"));
            s.sourcePath = readXmlValue(srcBlock, "source-name", "");
            const std::string loopStr = readXmlValue(srcBlock, "source-loop", "1");
            s.loop = (loopStr != "0" && loopStr != "false");
        }

        // <properties>
        size_t propCursor = 0;
        std::string propBlock;
        if (extractXmlTag(surfBody, "properties", propCursor, propBlock)) {
            const std::string pw = readXmlValue(propBlock, "perspectiveWarping", "1");
            s.perspectiveWarp = (pw != "0" && pw != "false");
            const std::string cols = readXmlValue(propBlock, "cols", "2");
            const std::string rows = readXmlValue(propBlock, "rows", "2");
            s.gridCols = std::max(1, std::atoi(cols.c_str()));
            s.gridRows = std::max(1, std::atoi(rows.c_str()));
        }

        // <vertices>
        std::vector<Vec2> verts;
        size_t vBlockCursor = 0;
        std::string vBlock;
        if (extractXmlTag(surfBody, "vertices", vBlockCursor, vBlock)) {
            size_t vc = 0;
            std::string vItem;
            while (extractXmlTag(vBlock, "vertex", vc, vItem)) {
                const float x = std::strtof(readXmlValue(vItem, "x", "0").c_str(), nullptr);
                const float y = std::strtof(readXmlValue(vItem, "y", "0").c_str(), nullptr);
                verts.push_back({x, y});
            }
        }

        // <texCoords>
        std::vector<Vec2> uvs;
        size_t tBlockCursor = 0;
        std::string tBlock;
        if (extractXmlTag(surfBody, "texCoords", tBlockCursor, tBlock)) {
            size_t tc = 0;
            std::string tItem;
            while (extractXmlTag(tBlock, "texCoord", tc, tItem)) {
                const float u = std::strtof(readXmlValue(tItem, "x", "0").c_str(), nullptr);
                const float v = std::strtof(readXmlValue(tItem, "y", "0").c_str(), nullptr);
                uvs.push_back({u, v});
            }
        }

        s.setVertices(std::move(verts));
        s.setTexCoords(std::move(uvs));
        s.ensureGeometryReady();
        p.surfaces.push_back(std::move(s));
        ++idx;
    }

    outProject = std::move(p);
    return true;
}

bool Project::loadFromFile(const std::string& path, Project& outProject, std::string* err) {
    std::ifstream in(path, std::ios::in | std::ios::binary);
    if (!in) {
        if (err) *err = "Nao foi possivel abrir o arquivo: " + path;
        return false;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    const std::string content = ss.str();

    // Detecta XML ou JSON pelo primeiro caractere não-branco
    const auto it = std::find_if(content.begin(), content.end(), [](unsigned char c) {
        return !std::isspace(c);
    });
    if (it != content.end() && *it == '<') {
        return fromLegacyXml(content, outProject, err);
    }
    return fromJson(content, outProject, err);
}

bool Project::saveToFile(const std::string& path, std::string* err) const {
    const std::string tmpPath = path + ".tmp";
    {
        std::ofstream out(tmpPath, std::ios::out | std::ios::binary | std::ios::trunc);
        if (!out) {
            if (err) *err = "Nao foi possivel criar arquivo temporario: " + tmpPath;
            return false;
        }
        const std::string data = toJson();
        out.write(data.data(), static_cast<std::streamsize>(data.size()));
        out.flush();
        if (!out.good()) {
            if (err) *err = "Erro ao gravar arquivo temporario: " + tmpPath;
            return false;
        }
    }
    // Substituição atômica (no Windows, remove destino antes de rename se existir)
#ifdef _WIN32
    std::remove(path.c_str());
#endif
    if (std::rename(tmpPath.c_str(), path.c_str()) != 0) {
        std::remove(tmpPath.c_str());
        if (err) *err = "Erro ao renomear arquivo temporario para: " + path;
        return false;
    }
    return true;
}

} // namespace pimapper
