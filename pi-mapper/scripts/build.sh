#!/usr/bin/env bash
# Script reproduzivel de build do PiMapper Headless Player no Raspberry Pi 3 B+
# Uso:
#   ./scripts/build.sh              # Build nativo no Raspberry Pi (Release otimizado)
#   ./scripts/build.sh --install-deps  # Instala dependencias apt minimas antes de compilar
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
BUILD_DIR="${ROOT_DIR}/build"

INSTALL_DEPS=0
for arg in "$@"; do
  case "$arg" in
    --install-deps) INSTALL_DEPS=1 ;;
  esac
done

if [[ "$INSTALL_DEPS" -eq 1 ]]; then
  echo "[1/4] Instalando dependencias minimas (sem pacotes recomendados)..."
  sudo apt-get update
  sudo apt-get install -y --no-install-recommends \
    build-essential cmake pkg-config \
    libdrm-dev libgbm-dev libegl-dev libgles2-mesa-dev \
    libavformat-dev libavcodec-dev libavutil-dev
fi

echo "[2/4] Configurando CMake (Release + Cortex-A53/NEON/LTO/gc-sections)..."
cmake -S "${ROOT_DIR}" -B "${BUILD_DIR}" \
  -DCMAKE_BUILD_TYPE=Release \
  -DPIMAPPER_RPI3_OPTIMIZE=ON \
  -DPIMAPPER_BUILD_TESTS=ON

echo "[3/4] Compilando (usando $(nproc) nucleos)..."
cmake --build "${BUILD_DIR}" --parallel "$(nproc)"

echo "[4/4] Executando testes unitarios (CTest)..."
ctest --test-dir "${BUILD_DIR}" --output-on-failure

if [[ -f "${BUILD_DIR}/pimapper" ]]; then
  echo ""
  echo "=== Binario gerado com sucesso ==="
  ls -lh "${BUILD_DIR}/pimapper"
  size "${BUILD_DIR}/pimapper" || true
  echo ""
  echo "Para instalar no sistema:"
  echo "  sudo cmake --install ${BUILD_DIR}"
  echo "  sudo cp ${ROOT_DIR}/systemd/pimapper.service /etc/systemd/system/"
  echo "  sudo systemctl daemon-reload && sudo systemctl enable --now pimapper.service"
fi
