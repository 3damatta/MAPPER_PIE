# Decisões Arquiteturais — PiMapper Monorepo

Este documento registra as decisões técnicas tomadas em cada fase do projeto, com justificativa baseada em limitações reais de hardware do **Raspberry Pi 3 Model B+** (BCM2837B0, Cortex-A53 quad-core 1,4 GHz, 1 GB LPDDR2 RAM, VideoCore IV GPU, Wi-Fi CYW43455 dual-band 2,4/5 GHz).

---

## Fase 0 — Reconhecimento e Definição de Stack

### 1. Commit base do fork (`ofxPiMapper`)
- **Origem:** `https://github.com/kr15h/ofxPiMapper`
- **Commit:** `88fa982d986c25822565fcd25d428d501a67eb62` (2025-03-02, autor: Krisjanis Rijnieks)
- **Licença:** MIT License (preservada integralmente em `pi-mapper/LICENSE.md`).
- **Organização:** Integrado como diretório `/pi-mapper` dentro do monorepo (sem submódulo git interno) para manter commits atômicos e histórico único.

### 2. Sistema Operacional do Raspberry Pi 3 B+
- **Escolha:** **Raspberry Pi OS Lite (32-bit / `armhf`), Bookworm (Debian 12)**, sem ambiente desktop.
- **Motivos:**
  1. **RAM (1 GB):** Em 32-bit (`armhf`), ponteiros e estruturas consomem menos memória que em 64-bit (`aarch64`), reduzindo o footprint de RAM do sistema operacional (~45–60 MB em idle no Lite 32-bit vs ~80–110 MB em 64-bit) e melhorando a localidade de cache L1/L2 no Cortex-A53.
  2. **Compatibilidade com BCM2837B0:** O próprio `README.md` do `ofxPiMapper` alerta que a imagem legada baseada em Stretch/Buster + DispmanX não funciona no Raspberry Pi 3 B+ com chip BCM2837B0. O Bookworm possui suporte estável e contínuo no kernel 6.1/6.6 LTS para o BCM2837B0 e o chip Wi-Fi CYW43455 (dual-band 2,4/5 GHz).
  3. **Rede / Hotspot (Fase 2):** Bookworm adota `NetworkManager` (`nmcli`) por padrão, permitindo subir ponto de acesso Wi-Fi (WPA2, 5 GHz com fallback 2,4 GHz) e modo cliente sem conflitos com `dhcpcd`.
  4. **Segurança e pacotes atuais:** FFmpeg 5.1+, Mesa 23+, GCC 12+, CMake 3.25+, `systemd` moderno.

### 3. Stack Gráfica: DRM/KMS + GBM + EGL + OpenGL ES 2.0
- **Escolha:** **DRM/KMS (`dtoverlay=vc4-kms-v3d`) + GBM + EGL + OpenGL ES 2.0**, rodando diretamente no framebuffer/TTY sem X11 e sem Wayland.
- **Por que descartamos a stack legada (`/opt/vc`, DispmanX, `ofxOMXPlayer`)?**
  - A Broadcom/Raspberry Pi Foundation removeu completamente as bibliotecas proprietárias `/opt/vc` (DispmanX, OpenMAX IL, MMAL) no Raspberry Pi OS Bookworm (e já estavam depreciadas no Bullseye).
  - `ofxOMXPlayer` depende de OpenMAX IL e **não compila nem executa** no Bookworm.
  - O driver open-source `vc4-kms-v3d` (Mesa VC4) oferece OpenGL ES 2.0 acelerado por hardware diretamente sobre DRM/KMS (`/dev/dri/card0` ou `/dev/dri/card1`) com VSync nativo via `drmModePageFlip`.

### 4. Decodificação de Vídeo por Hardware (Zero-Copy)
- **Escolha:** **V4L2 M2M (`/dev/video10`, módulo `bcm2835-codec`) via FFmpeg (`h264_v4l2m2m`) com exportação DMA-BUF → `EGLImageKHR` (`EGL_EXT_image_dma_buf_import`) → textura `GL_TEXTURE_EXTERNAL_OES`**.
- **Motivos:**
  - Mantém o frame decodificado (NV12/YUV420) diretamente na memória contígua (CMA) sem cópia CPU→GPU (`glTexSubImage2D` evitado).
  - A conversão YUV→RGB é feita diretamente pela unidade de amostragem de textura da GPU VideoCore IV no fragment shader via `samplerExternalOES`.
  - **Restrição importante de perfil de vídeo:** O bloco H.264 do VideoCore IV suporta até **H.264 High/Main Profile Level 4.1 (1080p30)**, mas não decodifica H.265/HEVC, VP9 ou AV1 em hardware. Por isso, na Fase 3 o app Flutter oferecerá transcodificação prévia no celular para **H.264 Main/High 720p30 (ou 1080p30), yuv420p, faststart**.
  - **Fallback seguro:** Sem decodificação por software silenciosa; caso um vídeo não seja compatível com o decodificador HW, o player reporta erro explícito na API/WebSocket para o app oferecer transcodificação.

### 5. Desacoplamento do monólito openFrameworks (Núcleo C++17 enxuto)
- **Análise comparativa:**
  | Critério | openFrameworks 0.12 (`linuxarmv7l`) | Núcleo C++17 enxuto extraído do `ofxPiMapper` |
  | :--- | :--- | :--- |
  | Dependências no Pi | ~150+ MB (GStreamer, Poco, Cairo, FreeImage, GLFW, Boost, etc.) | Mínimas: `libdrm`, `libgbm`, `libegl`, `libglesv2`, `libavcodec/format/util` |
  | Tempo de build nativo no Pi 3 B+ | 45–90 min (exige swap) | ~15–30 s (sem swap) |
  | Tamanho do binário (stripped) | ~12–18 MB | < 1 MB (redução > 90%) |
  | RAM em execução (1 vídeo 720p30) | ~140–220 MB | ~45–90 MB |
  | Controle de zero-copy DMA-BUF | Difícil (abstraído pelo GStreamer/`ofVideoPlayer`) | Total (acesso direto a `AVDRMFrameDescriptor` → `EGLImageKHR`) |
  | Compatibilidade `surfaces.xml` | Nativa via `ofxXmlSettings` | Mantida (leitor leve XML + formato nativo JSON) |
  | Testes unitários em host/CI | Complexo (requer janela GL) | Direto via CMake/CTest (lógica separada do backend GL) |

- **Decisão:** Na Fase 1, evoluiremos `/pi-mapper` para um **fork enxuto em C++17 puro** preservando integralmente o modelo de domínio do `ofxPiMapper` (tipos de superfície: `Triangle`, `Quad` com homografia perspectiva real via `HomographyHelper`, `GridWarp NxM`, `Hexagon`, `Circle`; camadas/presets; compatibilidade de leitura com `surfaces.xml` original + persistência rápida em JSON), substituindo o monólito oF + `ofxGui` + `ofxOMXPlayer` por um backend dedicado e mínimo de **DRM/KMS + EGL + GLES 2.0 + V4L2 M2M DMA-BUF**.
- **Nota sobre openFrameworks:** Mantemos documentado em `/docs/BASELINE.md` o mapeamento completo do `ofxPiMapper` original (oF 0.11/0.12) para referência de antes/depois.

### 6. Gargalos identificados no código original do `ofxPiMapper` (para corrigir na Fase 1)
1. **Alocação por frame em `QuadSurface::draw()`:** Quando `_perspectiveWarping` está ativo, copia `ofMesh m = mesh;` todo frame e chama `glMultMatrixf(_matrix)` (fixed-function legado). **Solução:** pré-calcular matriz de homografia 4×4 e VBO estático somente quando vértices mudam (`dirty` flag) e aplicar via `uniform mat4 uHomography` no vertex shader GLES 2.0.
2. **Vazamento de decodificadores em `OMXPlayerCache::unload()`:** Apenas chama `setPaused(true)` sem liberar o player nem a memória GPU/CMA ao trocar de vídeo. **Solução:** contagem de referências real (`shared_ptr` / refcount) com destruição e liberação imediata de buffers DMA-BUF/V4L2 quando nenhuma superfície usa o vídeo.
3. **Peso de GUI/edição local:** ~48% do código em `src/` (`Commands/` com 79 arquivos, `Gui/`, `UserInterface/`, `Application/Modes/`, `Info/`) existe apenas para edição local com mouse/teclado. **Solução:** remover completamente do player headless; toda edição passa a ser feita pelo app Flutter via WebSocket (Fase 2/3).
4. **Vazamento de memória em `SettingsLoader::load()`:** Aloca `new ofxXmlSettings()` e retorna `false` sem `delete` quando o arquivo não existe. **Solução:** RAII (`std::unique_ptr` / objetos em stack) em todo o projeto.
5. **Envio de geometria sem VBO:** `mesh.draw()` reenvia vértices da CPU para a GPU a cada frame. **Solução:** VBOs `GL_STATIC_DRAW` atualizados apenas sob demanda (evento de edição).

### 7. Limite de hardware conhecido no Raspberry Pi 3 B+ (Registro antecipado)
- O Raspberry Pi 3 B+ possui 1 GB de RAM compartilhada entre CPU e GPU (CMA) e 1 bloco decodificador H.264 hardware (VideoCore IV, largura de banda de memória LPDDR2 limitada a ~900 MHz).
- **Expectativa realista:**
  - **1 vídeo 720p30 mapeado em 2 a 8 superfícies** (mesma textura compartilhada por referência): totalmente viável, fluido a 30 fps estáveis, CPU < 30–40%.
  - **1 vídeo 1080p30 em 1 a 4 superfícies**: viável com bitrate ≤ 8–10 Mbps (H.264 Main/High, sem B-frames excessivos) e zero-copy DMA-BUF.
  - **Múltiplos vídeos 1080p simultâneos (2+ streams independentes):** **inviável no VideoCore IV** (excede a capacidade do bloco H.264 ~1080p30/40 agregado e banda de memória). Alternativa: usar vídeos 720p30 (ou 540p30) para streams simultâneos (máx. 2 streams 720p30 simultâneos) ou compartilhar o mesmo vídeo recortando regiões UV (`crop`/texCoords) por superfície — recurso que será suportado nativamente no editor Flutter!

---

## Fase 1 — Otimização e Modo Headless

### 1. Eliminação de alocações por frame e VBO estático
- No `ofxPiMapper` original, `QuadSurface::draw()` copiava `ofMesh` a cada frame e utilizava `glMultMatrixf()` legado.
- Na nossa implementação (`src/core/Surface.cpp` + `src/render/GlRenderer.cpp`), cada superfície mantém um contador monotônico `geometryVersion()`. O VBO/IBO (`GL_STATIC_DRAW`) e a matriz de homografia 4×4 só são recalculados e enviados à GPU quando ocorre uma edição real de vértices ou UVs.

### 2. Flags de compilação para Raspberry Pi 3 B+ (`CMakeLists.txt`)
- `-O3 -mcpu=cortex-a53 -mfpu=neon-fp-armv8 -mfloat-abi=hard`: gera instruções otimizadas para o Cortex-A53 com vetorização NEON e ABI hard-float (armhf).
- `-flto` (`INTERPROCEDURAL_OPTIMIZATION`): permite inlining entre unidades de tradução (`pimapper_core` + `pimapper`) e eliminação adicional de código morto.
- `-ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,--as-needed`: descarta funções/dados não referenciados e evita links desnecessários.
- `-fno-rtti -fvisibility=hidden -DNDEBUG` + `strip --strip-all`: reduz drasticamente a tabela de símbolos e metadados RTTI (binário esperado < 350–600 KB stripped vs ~12–18 MB do oF original).

### 3. Memória no Pi 3 B+ (`config.txt` + `MediaCache`)
- Com `dtoverlay=vc4-kms-v3d,cma-128`, a alocação de buffers gráficos e DMA-BUF vem do CMA do kernel Linux; por isso reduzimos `gpu_mem=64` (liberando ~192 MB de RAM frente ao setup legado de `gpu_mem=256`).
- `MediaCache` substitui o antigo `OMXPlayerCache` (que vazava decodificadores): compartilha 1 único `VideoDecoder` HW entre várias superfícies que apontam para o mesmo arquivo e destrói imediatamente decodificadores não usados via RAII.

### 4. Persistência leve e proteção do cartão SD
- Criado serializador/parser JSON próprio (zero dependências externas) com escrita atômica (`.tmp` → `rename`) + importador compatível com `surfaces.xml` legado do `ofxPiMapper`.
- `scripts/otimizar-os.sh` desabilita `bluetooth`, `triggerhappy`, `dphys-swapfile` e monta `/tmp` e `/var/log` em `tmpfs` (com opção `--enable-overlayfs` para produção).

---

## Fase 2 — Rede Local (Hotspot) e Servidor Integrado no Raspberry Pi

### 1. Hotspot Wi-Fi via NetworkManager (`nmcli`)
- **Escolha:** `NetworkManager` (`nmcli`) com `ipv4.method shared`, IP fixo `192.168.4.1/24` e DHCP nativo, preferência **5 GHz** (canal 36) com **fallback automático para 2,4 GHz** (canal 6).
- **Motivos:** No Raspberry Pi OS Bookworm, o `NetworkManager` já vem instalado e ativo por padrão; usar `nmcli` evita conflitos com `hostapd` + `dnsmasq` avulsos e permite alternar facilmente entre modo hotspot e modo cliente (`setup-hotspot.sh --client <SSID> <SENHA>`).
- **Ordem de boot:** `pimapper-hotspot.service` declara `Before=pimapper.service` com retry automático (`Restart=on-failure`, `RestartSec=5`), garantindo que a interface `192.168.4.1` esteja ativa antes do servidor fazer bind.

### 2. Servidor HTTP REST + WebSocket no mesmo processo do Player (zero OpenSSL)
- **Escolha:** Servidor POSIX sockets em C++17 puro rodando em thread dedicada dentro de `pimapper`, com implementações próprias mínimas de SHA-256 (checksum de upload) e SHA-1/Base64 (handshake RFC 6455 do WebSocket).
- **Motivos:** Evita puxar `libssl`/`libcrypto`, `boost::beast`, Node.js ou Python (economia de ~30–80 MB de RAM e vários MB de binário), mantendo comunicação direta via `std::mutex` com a cena renderizada (< 1 ms de latência interna).
- **Segurança:** Bind restrito a `192.168.4.1`, CORS fechado, token de 32 caracteres + senha WPA de 16 caracteres gerados aleatoriamente no primeiro boot, validação `isSafeFilename()` contra path traversal e gravação atômica `.part` → `rename`.

---

## Fase 3 — Aplicativo Flutter (`/app-flutter`)

### 1. Conexão Wi-Fi ao Hotspot sem Internet (Android API 29+)
- **Escolha:** `MethodChannel('br.pimapper/wifi_hotspot')` nativo em Kotlin (`MainActivity.kt`) utilizando `WifiNetworkSpecifier` + `ConnectivityManager.bindProcessToNetwork(network)`, evitando plugins de terceiros frequentemente quebrados em Android 13/14+.
- **Permissões declaradas:** `NEARBY_WIFI_DEVICES` (`neverForLocation`) para Android 13+, `ACCESS_FINE_LOCATION` (`maxSdkVersion=32`) para Android 8–12, `usesCleartextTraffic="true"` para comunicação local `192.168.4.1`, e no iOS `NSLocalNetworkUsageDescription` + `NSBonjourServices` (`_pimapper._tcp`).

### 2. Upload Resumível + Transcodificação para VideoCore IV
- `PiApiClient.uploadVideoResumable()` envia chunks de 1 MB com `Content-Range: bytes start-end/total`, calcula SHA-256 com `crypto` no cliente antes da finalização, mede velocidade em MB/s e permite cancelar e retomar exatamente do último offset confirmado.
- `TranscodeProfile` define os perfis otimizados para decodificação por hardware H.264 do Pi 3 B+: `720p30` (4 Mbps, recomendado) e `1080p30` (8 Mbps, 1 stream), `yuv420p`, `+faststart`, áudio opcional.

### 3. Editor em Tempo Real e Resiliência de Rede
- `PiWsClient` aplica throttling de ~30 msgs/s (33 ms) nos deltas de vértices, heartbeat (`ping`) a cada 5 s com medição de RTT, reconexão automática exponencial (1–3 s, meta < 5 s) e fila de comandos com reconciliação via `get_state`.
- Estado reativo com `ChangeNotifier` + pilha de Undo/Redo (50 passos), snap de 10 px, lupa de precisão durante arraste e zero dependências de codegen pesadas.



