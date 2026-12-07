#!/usr/bin/env bash
# Script de otimizacao do Raspberry Pi OS Lite (32-bit Bookworm) para PiMapper no Pi 3 B+
# Objetivos:
# - Reduzir tempo de boot (< 25 s)
# - Reduzir uso de RAM e CPU em idle
# - Proteger cartao SD (desabilitar swap, tmpfs em /tmp e /var/log, overlayfs opcional)
# - Configurar DRM/KMS (vc4-kms-v3d) + CMA 128 MB para decodificacao H.264 HW zero-copy
#
# Uso:
#   sudo ./scripts/otimizar-os.sh
#   sudo ./scripts/otimizar-os.sh --enable-overlayfs   # Ativa rootfs somente leitura (producao)
set -euo pipefail

if [[ "${EUID}" -ne 0 ]]; then
  echo "[ERRO] Execute como root: sudo $0"
  exit 1
fi

ENABLE_OVERLAYFS=0
for arg in "$@"; do
  case "$arg" in
    --enable-overlayfs) ENABLE_OVERLAYFS=1 ;;
  esac
done

echo "[1/6] Desabilitando servicos desnecessarios (Bluetooth, triggerhappy, modem, apt timers)..."
SERVICES_TO_DISABLE=(
  bluetooth.service
  hciuart.service
  triggerhappy.service
  triggerhappy.socket
  ModemManager.service
  apt-daily.timer
  apt-daily-upgrade.timer
  man-db.timer
  keyboard-setup.service
  raspi-config.service
)
for svc in "${SERVICES_TO_DISABLE[@]}"; do
  if systemctl list-unit-files | grep -q "^${svc}"; then
    systemctl disable --now "${svc}" 2>/dev/null || true
    echo "  - Desabilitado: ${svc}"
  fi
done

echo "[2/6] Desabilitando swap em cartao SD (protecao contra desgaste e latencia)..."
if systemctl list-unit-files | grep -q "^dphys-swapfile.service"; then
  dphys-swapfile swapoff 2>/dev/null || true
  dphys-swapfile uninstall 2>/dev/null || true
  systemctl disable --now dphys-swapfile.service 2>/dev/null || true
fi

echo "[3/6] Criando diretorios de dados do PiMapper (/var/lib/pimapper)..."
mkdir -p /var/lib/pimapper/media /var/lib/pimapper/projects /etc/pimapper
chown -R "${SUDO_USER:-pi}:${SUDO_USER:-pi}" /var/lib/pimapper 2>/dev/null || true

echo "[4/6] Configurando tmpfs para /tmp e /var/log (reduz escritas no SD)..."
if ! grep -q "# pimapper-tmpfs" /etc/fstab; then
  cat <<'EOF' >> /etc/fstab

# pimapper-tmpfs
tmpfs /tmp tmpfs defaults,noatime,nosuid,size=64m 0 0
tmpfs /var/log tmpfs defaults,noatime,nosuid,mode=0755,size=32m 0 0
EOF
fi

echo "[5/6] Aplicando ajustes em /boot/firmware/config.txt (DRM/KMS + CMA + boot rapido)..."
CONFIG_TXT="/boot/firmware/config.txt"
[[ ! -f "${CONFIG_TXT}" ]] && CONFIG_TXT="/boot/config.txt"

if [[ -f "${CONFIG_TXT}" ]] && ! grep -q "# === PIMAPPER CONFIG ===" "${CONFIG_TXT}"; then
  cat <<'EOF' >> "${CONFIG_TXT}"

# === PIMAPPER CONFIG ===
# Driver DRM/KMS aberto com 128 MB de CMA para buffers DMA-BUF de video H.264 HW
dtoverlay=vc4-kms-v3d,cma-128
# Com vc4-kms-v3d, o firmware precisa de pouca gpu_mem (64 MB e suficiente; o resto fica em CMA/RAM)
gpu_mem=64
# Desabilita Bluetooth no hardware (libera UART e reduz consumo)
dtoverlay=disable-bt
# Boot rapido sem splash nem atraso
disable_splash=1
boot_delay=0
# Desabilita overscan HDMI para mapeamento pixel-a-pixel exato
disable_overscan=1
EOF
fi

# Reduz log do journald em RAM
mkdir -p /etc/systemd/journald.conf.d
cat <<'EOF' > /etc/systemd/journald.conf.d/pimapper.conf
[Journal]
Storage=volatile
RuntimeMaxUse=16M
SystemMaxUse=16M
EOF

if [[ "${ENABLE_OVERLAYFS}" -eq 1 ]]; then
  echo "[6/6] Ativando OverlayFS via raspi-config (protecao total do cartao SD)..."
  echo "      ATENCAO: mantenha /var/lib/pimapper em particao separada gravavel se quiser salvar projetos/videos!"
  raspi-config nonint enable_overlayfs || true
else
  echo "[6/6] OverlayFS nao ativado (use --enable-overlayfs apos concluir a configuracao)."
fi

echo ""
echo "[OK] Otimizacao concluida. Reinicie o Raspberry Pi (sudo reboot) para aplicar config.txt e tmpfs."
