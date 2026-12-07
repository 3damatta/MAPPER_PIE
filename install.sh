#!/usr/bin/env bash
# ==============================================================================
# PiMapper — Instalador 1-Comando para Raspberry Pi 3 Model B+
# SO alvo: Raspberry Pi OS Lite (32-bit / armhf) — Bookworm (Debian 12)
#
# Uso direto via curl (substitua pela URL do seu repositorio Git):
#   curl -fsSL https://raw.githubusercontent.com/<USUARIO>/<REPO>/main/install.sh | \
#     sudo PIMAPPER_REPO_URL=https://github.com/<USUARIO>/<REPO>.git bash
#
# Ou apos clonar manualmente:
#   git clone https://github.com/<USUARIO>/<REPO>.git /opt/pimapper && sudo /opt/pimapper/install.sh
# ==============================================================================
set -euo pipefail

if [[ "${EUID}" -ne 0 ]]; then
  echo "[ERRO] Execute como root (use sudo)."
  exit 1
fi

INSTALL_DIR="${PIMAPPER_INSTALL_DIR:-/opt/pimapper}"
REPO_URL="${PIMAPPER_REPO_URL:-https://github.com/3damatta/MAPPER_PIE.git}"
BRANCH="${PIMAPPER_BRANCH:-main}"
PI_USER="${SUDO_USER:-pi}"
if ! id "${PI_USER}" >/dev/null 2>&1; then
  PI_USER="root"
fi

echo "============================================================"
echo " PiMapper — Instalacao Automatica (Raspberry Pi 3 B+)"
echo " Diretorio: ${INSTALL_DIR} | Usuario servico: ${PI_USER}"
echo "============================================================"

# 1. Obter / atualizar codigo-fonte via Git se necessario
SCRIPT_PATH="${BASH_SOURCE[0]:-}"
if [[ -n "${SCRIPT_PATH}" && -f "${SCRIPT_PATH}" ]]; then
  LOCAL_ROOT="$(cd "$(dirname "${SCRIPT_PATH}")" && pwd)"
else
  LOCAL_ROOT=""
fi

if [[ -n "${LOCAL_ROOT}" && -d "${LOCAL_ROOT}/pi-mapper" ]]; then
  INSTALL_DIR="${LOCAL_ROOT}"
  echo "[1/7] Usando repositorio local em ${INSTALL_DIR}"
else
  if [[ -z "${REPO_URL}" ]]; then
    echo "[ERRO] Defina PIMAPPER_REPO_URL=https://github.com/<usuario>/<repo>.git"
    exit 1
  fi
  echo "[1/7] Instalando git e baixando repositorio (${REPO_URL})..."
  apt-get update
  apt-get install -y --no-install-recommends git ca-certificates
  if [[ -d "${INSTALL_DIR}/.git" ]]; then
    git -C "${INSTALL_DIR}" fetch origin "${BRANCH}"
    git -C "${INSTALL_DIR}" checkout "${BRANCH}"
    git -C "${INSTALL_DIR}" pull --ff-only origin "${BRANCH}"
  else
    git clone --depth 1 --branch "${BRANCH}" "${REPO_URL}" "${INSTALL_DIR}"
  fi
fi

PI_MAPPER_DIR="${INSTALL_DIR}/pi-mapper"
chmod +x "${PI_MAPPER_DIR}/scripts/"*.sh

# 2. Dependencias minimas de compilacao, video HW, DRM/KMS e rede/hotspot
echo "[2/7] Instalando dependencias minimas (sem pacotes recomendados)..."
apt-get update
apt-get install -y --no-install-recommends \
  build-essential cmake pkg-config \
  libdrm-dev libgbm-dev libegl-dev libgles2-mesa-dev \
  libavformat-dev libavcodec-dev libavutil-dev \
  network-manager avahi-daemon qrencode v4l-utils iw

# 3. Otimizacao do Raspberry Pi OS (config.txt, tmpfs, servicos)
echo "[3/7] Otimizando Raspberry Pi OS para boot rapido e baixo consumo..."
"${PI_MAPPER_DIR}/scripts/otimizar-os.sh"

# 4. Build otimizado (Cortex-A53/NEON/LTO/gc-sections/strip) + CTest
echo "[4/7] Compilando PiMapper Headless Player + Servidor REST/WS..."
"${PI_MAPPER_DIR}/scripts/build.sh"

# 5. Instalacao do binario, scripts e permissoes
echo "[5/7] Instalando binario e unidades systemd..."
cmake --install "${PI_MAPPER_DIR}/build"

mkdir -p /usr/local/lib/pimapper /var/lib/pimapper/media /var/lib/pimapper/projects /etc/pimapper
cp "${PI_MAPPER_DIR}/scripts/setup-hotspot.sh" /usr/local/lib/pimapper/setup-hotspot.sh
chmod 755 /usr/local/lib/pimapper/setup-hotspot.sh
chown -R "${PI_USER}:${PI_USER}" /var/lib/pimapper /etc/pimapper

# Permite que o usuario do servico execute apenas reboot/shutdown via API
cat <<EOF > /etc/sudoers.d/pimapper
${PI_USER} ALL=(root) NOPASSWD: /sbin/reboot, /sbin/shutdown
EOF
chmod 440 /etc/sudoers.d/pimapper

# Ajusta User= na unidade systemd conforme usuario existente
sed "s/^User=.*/User=${PI_USER}/" "${PI_MAPPER_DIR}/systemd/pimapper.service" > /etc/systemd/system/pimapper.service
cp "${PI_MAPPER_DIR}/systemd/pimapper-hotspot.service" /etc/systemd/system/pimapper-hotspot.service

systemctl daemon-reload
systemctl enable NetworkManager.service
systemctl enable pimapper-hotspot.service
systemctl enable pimapper.service

# 6. Configurar Hotspot Wi-Fi + mDNS + QR Code de pareamento
echo "[6/7] Configurando Hotspot Wi-Fi (5 GHz com fallback 2,4 GHz) e token..."
/usr/local/lib/pimapper/setup-hotspot.sh || echo "[AVISO] Hotspot sera ativado no proximo boot."

# 7. Resumo final
echo ""
echo "============================================================"
echo " [OK] Instalacao do PiMapper concluida com sucesso!"
echo " - Binario:  /usr/local/bin/pimapper"
echo " - Hotspot:  pimapper-hotspot.service (192.168.4.1 / pimapper.local)"
echo " - Player:   pimapper.service (porta 8080)"
echo " - QR URI:   cat /etc/pimapper/pairing-uri.txt"
echo ""
echo " Reinicie o Raspberry Pi para aplicar config.txt (DRM/KMS + CMA):"
echo "   sudo reboot"
echo "============================================================"
