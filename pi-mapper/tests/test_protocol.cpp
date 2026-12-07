#include "core/Project.h"
#include "net/Protocol.h"
#include "net/Sha256.h"

#include <cstdio>
#include <mutex>
#include <string>

namespace {

int gFailures = 0;

void expect(bool cond, const char* msg) {
    if (!cond) {
        std::fprintf(stderr, "[FALHA] %s\n", msg);
        ++gFailures;
    }
}

void testSha256AndWebSocketAccept() {
    // Vetor oficial NIST: SHA-256("abc")
    const std::string h = pimapper::Sha256::hashHex("abc");
    expect(h == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
           "SHA-256('abc') deve bater com vetor NIST");

    // Vetor oficial RFC 6455 Sec-WebSocket-Accept
    const std::string accept = pimapper::computeWebSocketAcceptKey("dGhlIHNhbXBsZSBub25jZQ==");
    expect(accept == "s3pPLMBiTxaQ9kYGzzhZRbK+xOo=",
           "Sec-WebSocket-Accept deve bater com vetor RFC 6455");
}

void testFilenameSanitizationAndContentRange() {
    expect(pimapper::isSafeFilename("show_720p.mp4"), "Nome valido deve passar");
    expect(pimapper::isAllowedVideoExtension("show_720p.mp4"), "Extensao .mp4 valida");
    expect(!pimapper::isAllowedVideoExtension("script.sh"), "Extensao .sh bloqueada");
    expect(!pimapper::isSafeFilename("../etc/passwd"), "Path traversal ../ bloqueado");
    expect(!pimapper::isSafeFilename("sub/dir.mp4"), "Barra / bloqueada");
    expect(!pimapper::isSafeFilename("sub\\dir.mp4"), "Contrabarra \\ bloqueada");
    expect(!pimapper::isSafeFilename(".hidden.mp4"), "Arquivo oculto bloqueado");

    pimapper::ContentRange r{};
    expect(pimapper::parseContentRange("bytes 0-1048575/5242880", r), "Content-Range valido");
    expect(r.start == 0 && r.end == 1048575 && r.total == 5242880, "Valores Content-Range corretos");
    expect(!pimapper::parseContentRange("bytes 500-100/1000", r), "Content-Range invertido bloqueado");
    expect(!pimapper::parseContentRange("invalid", r), "Content-Range invalido bloqueado");
}

void testAuthStoreAndQr() {
    pimapper::AuthStore auth;
    auth.setPairingToken("tok_inicial_123456");
    expect(auth.isAuthorized("tok_inicial_123456"), "Token de pareamento aceito");
    expect(!auth.isAuthorized("invalido"), "Token invalido rejeitado");

    auth.authorizeDevice({"dev1", "Pixel 8", "dev_tok_abc"});
    expect(auth.isAuthorized("dev_tok_abc"), "Dispositivo autorizado aceito");
    expect(auth.revokeDevice("dev1"), "Revogacao deve retornar true");
    expect(!auth.isAuthorized("dev_tok_abc"), "Dispositivo revogado rejeitado");

    const std::string qr = pimapper::AuthStore::buildPairingQrUri(
        "PiMapper-01", "SenhaForte1234", "192.168.4.1", 8080, "tok_inicial_123456");
    expect(qr.find("pimapper://connect?ssid=PiMapper-01") == 0, "URI QR valida");
}

void testWebSocketProtocolFlow() {
    pimapper::Project project;
    project.canvasWidth = 1280;
    project.canvasHeight = 720;
    std::mutex mtx;

    int mutatedCount = 0;
    pimapper::PlaybackAction lastAction = pimapper::PlaybackAction::Stop;
    pimapper::ProtocolHandler::Callbacks cb;
    cb.onProjectMutated = [&] { ++mutatedCount; };
    cb.onPlayback = [&](pimapper::PlaybackAction a) { lastAction = a; };

    pimapper::ProtocolHandler handler(project, mtx, cb);

    // 1. Ping/Pong
    const std::string pong = handler.handleMessage(R"({"v":1,"id":"1","type":"ping"})");
    expect(pong.find("\"ok\":true") != std::string::npos && pong.find("\"pong\"") != std::string::npos,
           "Ping deve responder pong");

    // 2. Versao invalida
    const std::string badVer = handler.handleMessage(R"({"v":99,"id":"2","type":"ping"})");
    expect(badVer.find("UNSUPPORTED_VERSION") != std::string::npos, "Versao 99 deve falhar");

    // 3. Adicionar superficie quad
    const std::string addRes = handler.handleMessage(
        R"({"v":1,"id":"3","type":"surface_add","payload":{"id":"q1","surfaceType":"quad"}})");
    expect(addRes.find("\"ok\":true") != std::string::npos, "surface_add deve suceder");
    expect(project.surfaces.size() == 1, "Projeto deve ter 1 superficie");

    // 4. Delta de vertice em tempo real
    const std::string deltaRes = handler.handleMessage(
        R"({"v":1,"id":"4","type":"surface_vertices_delta","payload":{"id":"q1","index":0,"x":42.5,"y":99.0}})");
    expect(deltaRes.find("\"ok\":true") != std::string::npos, "surface_vertices_delta deve suceder");
    expect(project.surfaces[0].vertices()[0].x == 42.5f && project.surfaces[0].vertices()[0].y == 99.0f,
           "Vertice 0 atualizado corretamente");

    // 5. Atribuir video com protecao contra path traversal
    const std::string badPath = handler.handleMessage(
        R"({"v":1,"id":"5","type":"surface_update","payload":{"id":"q1","sourceType":"video","sourcePath":"../secret.mp4"}})");
    expect(badPath.find("INVALID_FILENAME") != std::string::npos, "Path traversal em sourcePath bloqueado");

    const std::string okUpdate = handler.handleMessage(
        R"({"v":1,"id":"6","type":"surface_update","payload":{"id":"q1","sourceType":"video","sourcePath":"clipe_720p.mp4","opacity":0.75}})");
    expect(okUpdate.find("\"ok\":true") != std::string::npos, "surface_update valido deve suceder");
    expect(project.surfaces[0].sourcePath == "clipe_720p.mp4", "sourcePath atualizado");

    // 6. Playback e modo de teste
    const std::string pbRes = handler.handleMessage(R"({"v":1,"id":"7","type":"playback","payload":{"action":"play"}})");
    expect(pbRes.find("\"ok\":true") != std::string::npos && lastAction == pimapper::PlaybackAction::Play,
           "Playback play disparado");

    const std::string tpRes = handler.handleMessage(R"({"v":1,"id":"8","type":"test_pattern","payload":{"mode":"grid"}})");
    expect(tpRes.find("\"ok\":true") != std::string::npos && project.testPattern == pimapper::TestPatternMode::Grid,
           "Modo de teste grid ativado");

    // 7. Remover superficie
    const std::string rmRes = handler.handleMessage(R"({"v":1,"id":"9","type":"surface_remove","payload":{"id":"q1"}})");
    expect(rmRes.find("\"ok\":true") != std::string::npos && project.surfaces.empty(),
           "surface_remove deve remover superficie");
    expect(mutatedCount >= 3, "Callback onProjectMutated chamado nas mutacoes");
}

} // namespace

int main() {
    testSha256AndWebSocketAccept();
    testFilenameSanitizationAndContentRange();
    testAuthStoreAndQr();
    testWebSocketProtocolFlow();

    if (gFailures == 0) {
        std::fprintf(stdout, "[OK] Todos os testes unitarios do protocolo passaram!\n");
        return 0;
    }
    std::fprintf(stderr, "[ERRO] %d falha(s) encontrada(s).\n", gFailures);
    return 1;
}
