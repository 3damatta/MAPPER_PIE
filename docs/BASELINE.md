# Baseline — ofxPiMapper Original (Fase 0)

Este documento registra o reconhecimento completo do repositório original `ofxPiMapper` (`kr15h/ofxPiMapper`) e define a metodologia e tabela de linha de base para medições no **Raspberry Pi 3 Model B+**.

---

## 1. Mapeamento do Repositório Original

- **Repositório:** `https://github.com/kr15h/ofxPiMapper`
- **Commit analisado:** `88fa982d986c25822565fcd25d428d501a67eb62` (2025-03-02)
- **Licença:** MIT (`pi-mapper/LICENSE.md`)
- **Versão de openFrameworks testada pelo upstream:** oF `0.11.0` (com `addons.make` voltado a oF + `ofxOMXPlayer` legado)

### 1.1 Dependências originais
| Dependência | Origem | Função no original | Situação no Pi 3 B+ (Bookworm) |
| :--- | :--- | :--- | :--- |
| `openFrameworks` | Core | Janela, loop, OpenGL, eventos, utilitários | Pesado (~150 MB deps, build ~60 min) |
| `ofxGui` | Core oF | Painéis de edição local | **Desnecessário** (modo headless) |
| `ofxXmlSettings` | Core oF | Leitura/escrita de `surfaces.xml` | Substituível por parser leve + JSON |
| `ofxOMXPlayer` | Externo (`jvcleave`) | Decodificação H.264 via OpenMAX IL (`/opt/vc`) | **Incompatível** com Bookworm (OMX removido) |
| `ofxJSON` / `ofxNetwork` | Exemplos remote | Controle remoto simples nos exemplos | Substituído por HTTP REST + WebSocket na Fase 2 |
| `ofxRPiCameraVideoGrabber` | Exemplo câmera | Captura de câmera CSI legada | **Não utilizado** |

### 1.2 Estrutura de pastas e volume de código (`pi-mapper/`)
| Diretório | Arquivos | Tamanho / Linhas | Papel | Destino na Fase 1 |
| :--- | :---: | :---: | :--- | :--- |
| `src/Application` | 14 | 2.059 linhas | App principal, `SettingsLoader` (XML) e 5 modos interativos | Substituir por `PlayerApp` headless + loader JSON/XML |
| `src/Commands` | 79 | 1.831 linhas | Padrão Command para undo/redo da GUI local | **Remover** (undo/redo fica no App Flutter) |
| `src/Gui` | 17 | 1.732 linhas | Widgets de edição (LayerPanel, ProjectionEditor, etc.) | **Remover** |
| `src/Info` | 2 | 70 linhas | Overlay de ajuda/texto na tela | **Remover** |
| `src/MediaServer` | 4 | 619 linhas | Gerenciamento de mídia + `DirectoryWatcher` | Reconstruir enxuto com cache por refcount |
| `src/Sources` | 12 | 556 linhas | `BaseSource`, `VideoSource`, `ImageSource`, `FboSource`, `OMXPlayerCache` | Reescrever `VideoSource` (V4L2 M2M DMA-BUF) + `ImageSource` |
| `src/Surfaces` | 19 | 2.388 linhas | `Triangle`, `Quad`, `GridWarp`, `Hexagon`, `Circle`, `SurfaceManager`, `SurfaceStack` | **Preservar lógica**, migrar para VBO + shader GLES 2.0 |
| `src/Types` | 4 | 333 linhas | `Vec2`, `Vec3` | Simplificar para structs POD leves |
| `src/UserInterface` | 8 | 409 linhas | Joints (círculos arrastáveis), `RadioList` | **Remover** |
| `src/Utils` | 2 | 135 linhas | `HomographyHelper` (eliminação de Gauss 8×8) | **Preservar** e otimizar |
| `src/` (raiz) | 3 | 335 linhas | `ofxPiMapper.{h,cpp}`, `Mode.h` | Substituir por ponto de entrada headless |
| `example_*` (7 pastas) | 112 | ~8.430 KB | Exemplos com vídeos/imagens de teste | **Remover do build** |
| `patches/` | 6 | ~130 KB | Patches antigos para MSYS2/Windows | **Remover** |
| **TOTAL `src/`** | **164** | **10.467 linhas** | — | **Fase 1 concluída: 18 arquivos (-89,0%), 2.457 linhas (-76,5%)** |

### 1.3 Tipos de Fonte (`Sources/`)
1. **Vídeo (`SOURCE_TYPE_VIDEO`):** `VideoSource` — usava `ofxOMXPlayer` no Pi (via `OMXPlayerCache`, que nunca liberava memória ao dar `unload`) e `ofVideoPlayer` em desktop.
2. **Imagem (`SOURCE_TYPE_IMAGE`):** `ImageSource` — carrega PNG/JPG como textura estática.
3. **FBO (`SOURCE_TYPE_FBO`):** `FboSource` — fontes procedurais geradas por código em C++ (usado para padrões de teste/calibração na Fase 2, como grade e cores).

### 1.4 Tipos de Superfície (`Surfaces/`)
1. **Triângulo (`TRIANGLE_SURFACE`):** 3 vértices, 3 coordenadas UV.
2. **Quadrilátero (`QUAD_SURFACE`):** 4 vértices, 4 UVs, com opção `perspectiveWarping` (homografia 3×3 expandida para matriz 4×4 via `HomographyHelper::findHomography`).
3. **Grid Warp (`GRID_WARP_SURFACE`):** grade `N × M` editável (padrão 2×2) composta por sub-quads triangulados.
4. **Hexágono (`HEXAGON_SURFACE`):** 6 vértices externos + 1 centro (6 triângulos em leque).
5. **Círculo (`CIRCLE_SURFACE`):** herda de `QuadSurface` com máscara circular.

### 1.5 Sistema de Configuração Original (`surfaces.xml`)
- Gerenciado por `SettingsLoader` usando `ofxXmlSettings` (TinyXML).
- Estrutura: múltiplos blocos `<surfaces>` (presets), cada um contendo `<surface type="..."><source>...</source><vertices>...</vertices><texCoords>...</texCoords></surface>`.
- Problemas identificados: parser XML lento/verboso, vazamento de `new ofxXmlSettings()` em caso de erro de leitura, comentário `TODO` no código original indicando que o salvamento de múltiplos presets era incompleto.

---

## 2. Linha de Base no Hardware (Raspberry Pi 3 B+)

> **Nota de ambiente:** A Fase 0 foi executada em estação Windows (sem hardware Raspberry Pi 3 B+ conectado diretamente neste momento). A tabela abaixo registra os valores de referência documentados para o `ofxPiMapper` original + o protocolo exato para coletar as medições reais no Pi 3 B+ assim que o cartão SD for gravado.

### 2.1 Tabela Comparativa (Baseline vs. Meta Fase 1)

| Métrica | Referência `ofxPiMapper` Original (oF + GUI) | Medição Real no Pi 3 B+ (Original) | Meta Fase 1 (Fork Enxuto) | Medição Real no Pi 3 B+ (Fase 1) |
| :--- | :---: | :---: | :---: | :---: |
| **Tempo de boot até vídeo projetando** | ~35–50 s (com X11/serviços padrão) | _[a medir no Pi]_ | **< 25 s** | _[a medir na Fase 1]_ |
| **Tamanho do binário (stripped)** | ~12–18 MB (oF + addons) | _[a medir no Pi]_ | **< 1,5 MB (> 85% menor)** | _[a medir na Fase 1]_ |
| **Uso de RAM (1 vídeo 720p30, 2+ superfícies)** | ~160–240 MB (+ gpu_mem 256 MB) | _[a medir no Pi]_ | **< 250 MB (total SO + app)** | _[a medir na Fase 1]_ |
| **CPU média (1 vídeo 720p30, 2+ superfícies)** | ~45–75% (picos com `QuadSurface` copy) | _[a medir no Pi]_ | **< 50%** | _[a medir na Fase 1]_ |
| **FPS médio / estabilidade (30 min)** | 25–30 fps (quedas em perspective warp) | _[a medir no Pi]_ | **30,0 fps estável (0 drops)** | _[a medir na Fase 1]_ |
| **Temperatura SoC (30 min carga)** | ~62–72 °C (sem dissipador) | _[a medir no Pi]_ | **< 75 °C (sem throttling)** | _[a medir na Fase 1]_ |

### 2.2 Como Medir no Raspberry Pi 3 B+ (Procedimento Reproduzível)

Execute os comandos abaixo no Raspberry Pi 3 B+ rodando Raspberry Pi OS Lite 32-bit (Bookworm):

```bash
# 1. Tempo de boot (kernel + userspace + serviço do player)
systemd-analyze
systemd-analyze blame | head -n 15
systemd-analyze critical-chain pimapper.service

# 2. Tamanho do binário
ls -lh /usr/local/bin/pimapper
size /usr/local/bin/pimapper

# 3. Amostragem de CPU, RAM, Temperatura e Throttling por 30 minutos (1 amostra a cada 5 s)
# Salva em /tmp/baseline_30min.csv
echo "timestamp,cpu_pct,ram_used_mb,app_rss_mb,temp_c,throttled" > /tmp/baseline_30min.csv
for i in $(seq 1 360); do
  TS=$(date +%H:%M:%S)
  CPU=$(top -bn1 | awk '/^%Cpu/ {print 100 - $8}')
  RAM=$(free -m | awk '/^Mem:/ {print $3}')
  APP_RSS=$(ps -C pimapper -o rss= | awk '{sum+=$1} END {printf "%.1f", sum/1024}')
  TEMP=$(vcgencmd measure_temp | cut -d= -f2 | tr -d "'C")
  THR=$(vcgencmd get_throttled | cut -d= -f2)
  echo "$TS,$CPU,$RAM,$APP_RSS,$TEMP,$THR" >> /tmp/baseline_30min.csv
  sleep 5
done

# 4. Verificação de decodificador H.264 por hardware (V4L2 M2M) e DRM/KMS
v4l2-ctl --list-devices
v4l2-ctl --list-formats-out -d /dev/video10
ls -l /dev/dri/
```

Os logs de FPS do player (registrados sob demanda com `--benchmark` ou via endpoint `/api/status` na Fase 2) fornecerão `fps_avg`, `fps_min`, `frames_dropped` e `decode_mode` (`v4l2m2m_dmabuf`) para preenchimento direto desta tabela.
