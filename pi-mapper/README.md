# PiMapper — Player Headless Otimizado para Raspberry Pi 3 B+

Fork enxuto e otimizado derivado do [ofxPiMapper](https://github.com/kr15h/ofxPiMapper) (Licença MIT, ver [LICENSE.md](LICENSE.md)), reprojetado para rodar **sem GUI local, sem X11/Wayland e sem openFrameworks** diretamente sobre **DRM/KMS + GBM + EGL + OpenGL ES 2.0 + V4L2 M2M (H.264 hardware zero-copy DMA-BUF)**.

## Requisitos de Sistema (Raspberry Pi 3 B+)
- **SO:** Raspberry Pi OS Lite **32-bit (`armhf`) — Bookworm (Debian 12)**
- **Driver gráfico:** `dtoverlay=vc4-kms-v3d,cma-128` e `gpu_mem=64` (ver [config.txt.snippet](config/config.txt.snippet))
- **Saída:** HDMI conectado antes ou durante o boot

## Instalação Passo a Passo no Raspberry Pi 3 B+

### 1. Otimizar o Sistema Operacional
```bash
cd /home/pi/pimapper/pi-mapper
chmod +x scripts/otimizar-os.sh scripts/build.sh
sudo ./scripts/otimizar-os.sh
sudo reboot
```

### 2. Compilar e Testar (Build Nativo no Pi ~20 s)
```bash
cd /home/pi/pimapper/pi-mapper
./scripts/build.sh --install-deps
```

### 3. Instalar Binário e Serviço `systemd`
```bash
sudo cmake --install build
sudo cp systemd/pimapper.service /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable --now pimapper.service
```

### 4. Verificar Status e Benchmark
```bash
# Verificar se o servico subiu
sudo systemctl status pimapper.service

# Teste rapido com padrao de grade por 15 segundos
sudo systemctl stop pimapper.service
/usr/local/bin/pimapper --test-pattern grid --benchmark 15
```

## Cross-Compile (Opcional — em host Linux x86_64)
```bash
cmake -S . -B build-rpi3 \
  -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-rpi3-armhf.cmake \
  -DRPI_SYSROOT=/caminho/para/sysroot-bookworm-armhf \
  -DCMAKE_BUILD_TYPE=Release
cmake --build build-rpi3 --parallel
```

## Flags de Otimização Aplicadas
- `-O3 -mcpu=cortex-a53 -mfpu=neon-fp-armv8 -mfloat-abi=hard`
- `-flto` (Link-Time Optimization via `INTERPROCEDURAL_OPTIMIZATION`)
- `-ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,--as-needed`
- `-fno-rtti -fvisibility=hidden -DNDEBUG`
- `strip --strip-all` automático em `Release`

## Formato de Projeto
- **Nativo:** JSON leve (`/var/lib/pimapper/projects/default.json`) com gravação atômica (`.tmp` → `rename`).
- **Legado:** Compatível com leitura direta de arquivos `surfaces.xml` do `ofxPiMapper` original (`--project surfaces.xml`).
