# PiMapper Monorepo — Raspberry Pi 3 B+ Headless Player + App Flutter

Sistema completo de **projection mapping embarcado** composto por:
1. **`/pi-mapper`** — Fork enxuto e otimizado em C++17 derivado do [ofxPiMapper](https://github.com/kr15h/ofxPiMapper), rodando **sem GUI local, sem X11/Wayland e sem openFrameworks** diretamente sobre **DRM/KMS + GBM + EGL + OpenGL ES 2.0 + V4L2 M2M (H.264 hardware zero-copy DMA-BUF)**, com hotspot Wi-Fi automático (`NetworkManager`) e servidor HTTP REST + WebSocket integrado.
2. **`/app-flutter`** — Aplicativo Flutter (Android API 26+ primeiro, iOS compatível) em tema escuro e português do Brasil para conectar ao hotspot do Pi, enviar vídeos com retomada/SHA-256 e mapear superfícies em tempo real.

---

## Instalação em 1 Comando no Raspberry Pi 3 B+

Pré-requisito: cartão SD com **Raspberry Pi OS Lite (32-bit / `armhf`) — Bookworm (Debian 12)** e acesso à internet na primeira instalação.

Após subir este monorepo para o seu repositório Git, execute **um único comando** no Raspberry Pi:

```bash
curl -fsSL https://raw.githubusercontent.com/<SEU_USUARIO>/<SEU_REPO>/main/install.sh | \
  sudo PIMAPPER_REPO_URL=https://github.com/<SEU_USUARIO>/<SEU_REPO>.git bash
```

Ou clonando diretamente:

```bash
git clone https://github.com/<SEU_USUARIO>/<SEU_REPO>.git /opt/pimapper && sudo /opt/pimapper/install.sh
```

O instalador ([install.sh](install.sh)) automaticamente:
- Instala as dependências mínimas (`libdrm`, `libgbm`, `libegl`, `libgles2`, `libav*`, `network-manager`, `avahi-daemon`, `qrencode`).
- Otimiza o Raspberry Pi OS (`vc4-kms-v3d,cma-128`, `gpu_mem=64`, `tmpfs`, sem swap/Bluetooth/serviços ociosos).
- Compila `/pi-mapper` com `-O3 -mcpu=cortex-a53 -mfpu=neon-fp-armv8 -mfloat-abi=hard -flto --gc-sections` + `strip` e executa os testes `CTest`.
- Configura e ativa o hotspot Wi-Fi (5 GHz com fallback 2,4 GHz, IP `192.168.4.1`, mDNS `pimapper.local`) e gera senha WPA2 + token + QR Code de pareamento (`/etc/pimapper/pairing-uri.txt`).
- Habilita `pimapper-hotspot.service` e `pimapper.service` para subir automaticamente no boot.

---

## Build do Aplicativo Android (`/app-flutter`)

```bash
cd app-flutter
flutter pub get
flutter analyze
flutter test
flutter build apk --release
```
O APK estará em `app-flutter/build/app/outputs/flutter-apk/app-release.apk`. Ver detalhes em [app-flutter/README.md](app-flutter/README.md).

---

## Estrutura e Documentação

- [install.sh](install.sh) — Instalador 1-comando para o Raspberry Pi 3 B+
- [pi-mapper/README.md](pi-mapper/README.md) — Detalhes de build nativo, cross-compile e serviços do player
- [app-flutter/README.md](app-flutter/README.md) — Guia de build, permissões e testes do app Flutter
- [docs/DECISOES.md](docs/DECISOES.md) — Decisões arquiteturais (OS, DRM/KMS, V4L2 M2M, rede, app)
- [docs/BASELINE.md](docs/BASELINE.md) — Linha de base do `ofxPiMapper` original vs. fork enxuto
- [docs/PROTOCOLO.md](docs/PROTOCOLO.md) — Especificação completa REST, Upload Resumível e WebSocket v1
- [docs/TESTES_HARDWARE.md](docs/TESTES_HARDWARE.md) — Checklist manual e scripts de benchmark no hardware

---

## Licenças e Créditos

Este projeto é distribuído sob a **Licença MIT** ([LICENSE](LICENSE)), respeitando integralmente a licença MIT do [ofxPiMapper](https://github.com/kr15h/ofxPiMapper) (Copyright © 2014–2021 Krisjanis Rijnieks and contributors, preservada em [pi-mapper/LICENSE.md](pi-mapper/LICENSE.md)) e o algoritmo de homografia originalmente derivado do ecossistema [openFrameworks](https://openframeworks.cc) (Licença MIT).
