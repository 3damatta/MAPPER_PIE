# Protocolo de Comunicação PiMapper v1 (REST + Upload Resumível + WebSocket)

Este documento especifica a API de rede local entre o **Raspberry Pi 3 B+** (`pimapper` em `192.168.4.1:8080` ou `pimapper.local:8080`) e o **Aplicativo Flutter** (`/app-flutter`).

---

## 1. Rede, Descoberta e Segurança

- **Hotspot:** IP fixo `192.168.4.1/24`, DHCP automático via NetworkManager (`ipv4.method shared`), WPA2-AES (RSN/CCMP), 5 GHz preferencial (canal 36) com fallback 2,4 GHz (canal 6).
- **mDNS:** Serviço `_pimapper._tcp` anunciado na porta `8080` (`pimapper.local`).
- **Bind restrito:** O servidor faz bind em `192.168.4.1:8080` (acessível apenas na rede local do hotspot).
- **CORS:** Estritamente fechado (`http://192.168.4.1:8080` e `http://pimapper.local:8080`).
- **Autenticação:**
  - HTTP REST: cabeçalho `Authorization: Bearer <TOKEN>`.
  - WebSocket: cabeçalho `Authorization: Bearer <TOKEN>` ou query string `/ws?token=<TOKEN>`.
- **QR Code de Pareamento:**
  ```
  pimapper://connect?ssid=<SSID>&pass=<SENHA_WPA>&host=192.168.4.1&port=8080&token=<TOKEN>
  ```

---

## 2. Endpoints HTTP REST

| Método | Rota | Auth | Descrição |
| :--- | :--- | :---: | :--- |
| `GET` | `/` | Não | Página web leve de backup (status + envio de vídeo sem o app). |
| `GET` | `/api/health` | Não | Verificação de saúde (`{"ok":true,"v":1}`). |
| `GET` | `/api/status` | Sim | Telemetria: `cpuPercent`, `tempCelsius`, `freeDiskBytes`, `ramUsedMb`, `fps`, `activeVideo`. |
| `GET` | `/api/videos` | Sim | Lista vídeos em `/var/lib/pimapper/media` (`name`, `size`, `mtime`). |
| `PUT` | `/api/videos/{name}` | Sim | Upload de vídeo com retomada (`Content-Range`) e checksum `X-Content-SHA256`. |
| `DELETE` | `/api/videos/{name}` | Sim | Remove vídeo do Pi. |
| `GET` | `/api/projects` | Sim | Lista projetos salvos em `/var/lib/pimapper/projects`. |
| `POST` | `/api/system/restart-app` | Sim | Reinicia o processo do player (gerenciado pelo `systemd`). |
| `POST` | `/api/system/reboot` | Sim | Reinicia o Raspberry Pi com segurança. |
| `POST` | `/api/system/shutdown` | Sim | Desliga o Raspberry Pi com segurança. |

### 2.1 Upload Resumível de Vídeo (`PUT /api/videos/{name}`)

1. **Validação de segurança:** `name` passa por `isSafeFilename()` (rejeita `..`, `/`, `\`, caracteres de controle, nomes > 128 chars) e `isAllowedVideoExtension()` (`.mp4`, `.mkv`, `.mov`, `.m4v`, `.h264`).
2. **Limite e espaço livre:** Rejeita arquivos > 1 GB (`413 FILE_TOO_LARGE`) e verifica espaço livre via `statvfs` com margem mínima de 64 MB (`507 INSUFFICIENT_STORAGE`).
3. **Chunks com retomada:**
   - Cabeçalho `Content-Range: bytes <start>-<end>/<total>`
   - Grava em arquivo oculto temporário `.{name}.part` no offset `start`.
   - Se `start + written < total`: responde `206 Partial Content` com `{"ok":true,"complete":false,"received":<bytes>}`.
   - Se a conexão cair, o cliente retoma enviando a partir do último offset confirmado.
4. **Finalização atômica e SHA-256:**
   - No último chunk, envia cabeçalho `X-Content-SHA256: <hex-64>`.
   - O Pi calcula SHA-256 do `.part`. Se divergir, apaga o `.part` e retorna `422 CHECKSUM_MISMATCH`.
   - Se conferir, faz `rename(.{name}.part, {name})` atomicamente e retorna `201 Created` com `{"ok":true,"complete":true,"file":"...","sha256":"..."}`.

---

## 3. Protocolo WebSocket em Tempo Real (`/ws`)

Todas as mensagens são JSON UTF-8 com versão explícita (`"v": 1`) e correlação por `"id"`.

### 3.1 Envelope Padrão
**Requisição (App → Pi):**
```json
{
  "v": 1,
  "id": "req-001",
  "type": "surface_vertices_delta",
  "payload": { "id": "quad_1", "index": 0, "x": 120.5, "y": 85.0 }
}
```
**Resposta de Sucesso (Pi → App):**
```json
{
  "v": 1,
  "id": "req-001",
  "ok": true,
  "type": "surface_vertices_delta",
  "data": { "id": "quad_1" }
}
```
**Resposta de Erro (Pi → App):**
```json
{
  "v": 1,
  "id": "req-001",
  "ok": false,
  "error": { "code": "NOT_FOUND", "message": "Superficie nao encontrada" }
}
```

### 3.2 Tipos de Mensagem Suportados
| `type` | `payload` | Descrição |
| :--- | :--- | :--- |
| `ping` | `{}` | Heartbeat (responde `pong`). Recomendado a cada 5 s. |
| `get_state` | `{}` | Retorna o JSON completo do projeto ativo (usado para reconciliação após reconexão). |
| `surface_add` | `{"id","surfaceType","gridCols","gridRows"}` | Cria superfície (`triangle`, `quad`, `grid_warp`, `hexagon`, `circle`). |
| `surface_vertices_delta` | `{"id","index","x","y","u","v"}` | Atualiza 1 vértice ou UV em tempo real (throttling cliente ~30 msg/s). |
| `surface_update` | `{"id","name","layer","visible","opacity","brightness","perspectiveWarp","sourceType","sourcePath","loop","volume"}` | Atualiza propriedades da superfície ou vídeo atribuído. |
| `surface_remove` | `{"id"}` | Remove superfície. |
| `playback` | `{"action":"play\|pause\|stop\|next"}` | Controla reprodução dos vídeos. |
| `test_pattern` | `{"mode":"off\|grid\|bars"}` | Alterna modo de teste (grade de alinhamento / barras de cor). |
| `project_save` | `{"name"}` | Salva projeto atual no Pi de forma atômica. |
| `project_load` | `{"name"}` | Carrega projeto salvo e sincroniza decodificadores HW. |

---

## 4. Códigos de Erro Padronizados

| Código | HTTP / WS | Causa |
| :--- | :---: | :--- |
| `UNAUTHORIZED` | HTTP 401 | Token ausente ou inválido. |
| `UNSUPPORTED_VERSION` | WS | Campo `v` diferente de `1`. |
| `INVALID_MESSAGE` | WS | JSON malformado ou sem `type`. |
| `INVALID_PAYLOAD` | WS | Campos obrigatórios ausentes no `payload`. |
| `INVALID_FILENAME` | HTTP 400 / WS | Tentativa de path traversal ou caracteres proibidos. |
| `INVALID_CONTENT_RANGE` | HTTP 400 | Cabeçalho `Content-Range` inválido. |
| `NOT_FOUND` | HTTP 404 / WS | Superfície, vídeo ou projeto não encontrado. |
| `OUT_OF_RANGE` | WS | Índice de vértice/UV fora do limite da superfície. |
| `FILE_TOO_LARGE` | HTTP 413 | Upload excede o limite configurado (1 GB). |
| `CHECKSUM_MISMATCH` | HTTP 422 | SHA-256 recebido não confere com o arquivo gravado. |
| `INSUFFICIENT_STORAGE` | HTTP 507 | Espaço livre insuficiente no cartão SD. |
| `UNKNOWN_TYPE` | WS | Tipo de comando desconhecido. |
