#!/usr/bin/env bash
# Configura o hotspot Wi-Fi do Raspberry Pi 3 B+ via NetworkManager (nmcli)
# - IP fixo: 192.168.4.1/24 com DHCP automatico (ipv4.method shared)
# - Banda 5 GHz preferencial (canal 36) com fallback automatico para 2,4 GHz (canal 6)
# - Senha WPA2/WPA3 forte e token de pareamento gerados no primeiro boot
# - Anuncio mDNS: pimapper.local (_pimapper._tcp na porta 8080)
# - Modo cliente alternativo: sudo ./setup-hotspot.sh --client "SSID" "SENHA"
set -euo pipefail

if [[ "${EUID}" -ne 0 ]]; then
  echo "[ERRO] Execute como root: sudo $0"
  exit 1
fi

CONF_DIR="/etc/pimapper"
HOTSPOT_CONF="${CONF_DIR}/hotspot.env"
TOKEN_FILE="${CONF_DIR}/token"
CONN_NAME="pimapper-ap"
IFACE="${PIMAPPER_WIFI_IFACE:-wlan0}"
IP_CIDR="192.168.4.1/24"
PORT="8080"

mkdir -p "${CONF_DIR}"
chmod 750 "${CONF_DIR}"

# Modo cliente Wi-Fi alternativo
if [[ "${1:-}" == "--client" ]]; then
  CLIENT_SSID="${2:-}"
  CLIENT_PASS="${3:-}"
  if [[ -z "${CLIENT_SSID}" || -z "${CLIENT_PASS}" ]]; then
    echo "Uso: sudo $0 --client <SSID> <SENHA>"
    exit 1
  fi
  echo "[HOTSPOT] Desativando AP e conectando em modo cliente a '${CLIENT_SSID}'..."
  nmcli connection down "${CONN_NAME}" 2>/dev/null || true
  nmcli device wifi connect "${CLIENT_SSID}" password "${CLIENT_PASS}" ifname "${IFACE}"
  echo "[OK] Conectado em modo cliente."
  exit 0
fi

# Carrega ou gera configuracao inicial segura no primeiro boot
if [[ -f "${HOTSPOT_CONF}" ]]; then
  # shellcheck disable=SC1090
  source "${HOTSPOT_CONF}"
fi

SSID="${SSID:-PiMapper-$(hostname | tail -c 5)}"
PASSWORD="${PASSWORD:-$(tr -dc 'A-HJ-NP-Za-km-z2-9' </dev/urandom | head -c 16)}"
CHANNEL_5G="${CHANNEL_5G:-36}"
CHANNEL_2G="${CHANNEL_2G:-6}"
COUNTRY="${COUNTRY:-BR}"

cat <<EOF > "${HOTSPOT_CONF}"
SSID="${SSID}"
PASSWORD="${PASSWORD}"
CHANNEL_5G="${CHANNEL_5G}"
CHANNEL_2G="${CHANNEL_2G}"
COUNTRY="${COUNTRY}"
EOF
chmod 600 "${HOTSPOT_CONF}"

if [[ ! -f "${TOKEN_FILE}" ]]; then
  tr -dc 'A-Za-z0-9' </dev/urandom | head -c 32 > "${TOKEN_FILE}"
  chmod 600 "${TOKEN_FILE}"
fi
TOKEN="$(cat "${TOKEN_FILE}")"

# Define dominio regulatorio Wi-Fi (habilita canais 5 GHz no CYW43455)
iw reg set "${COUNTRY}" 2>/dev/null || true
rfkill unblock wifi 2>/dev/null || true

# Configura mDNS (pimapper.local) via Avahi
hostnamectl set-hostname pimapper 2>/dev/null || true
if [[ -d /etc/avahi/services ]]; then
  cat <<EOF > /etc/avahi/services/pimapper.service
<?xml version="1.0" standalone='no'?>
<!DOCTYPE service-group SYSTEM "avahi-service.dtd">
<service-group>
  <name replace-wildcards="yes">PiMapper on %h</name>
  <service>
    <type>_pimapper._tcp</type>
    <port>${PORT}</port>
    <txt-record>v=1</txt-record>
    <txt-record>host=192.168.4.1</txt-record>
  </service>
</service-group>
EOF
  systemctl enable --now avahi-daemon 2>/dev/null || true
  systemctl reload avahi-daemon 2>/dev/null || true
fi

create_and_up_ap() {
  local band="$1"
  local chan="$2"
  nmcli connection delete "${CONN_NAME}" 2>/dev/null || true
  nmcli connection add type wifi ifname "${IFACE}" con-name "${CONN_NAME}" autoconnect yes ssid "${SSID}" \
    802-11-wireless.mode ap \
    802-11-wireless.band "${band}" \
    802-11-wireless.channel "${chan}" \
    ipv4.method shared \
    ipv4.addresses "${IP_CIDR}" \
    ipv6.method disabled \
    wifi-sec.key-mgmt wpa-psk \
    wifi-sec.proto rsn \
    wifi-sec.pairwise ccmp \
    wifi-sec.group ccmp \
    wifi-sec.psk "${PASSWORD}"
  nmcli connection up "${CONN_NAME}"
}

echo "[HOTSPOT] Subindo AP '${SSID}' em 5 GHz (canal ${CHANNEL_5G})..."
if ! create_and_up_ap "a" "${CHANNEL_5G}"; then
  echo "[HOTSPOT] Aviso: 5 GHz indisponivel; aplicando fallback para 2,4 GHz (canal ${CHANNEL_2G})..."
  create_and_up_ap "bg" "${CHANNEL_2G}"
fi

QR_URI="pimapper://connect?ssid=${SSID}&pass=${PASSWORD}&host=192.168.4.1&port=${PORT}&token=${TOKEN}"
echo "${QR_URI}" > "${CONF_DIR}/pairing-uri.txt"
chmod 600 "${CONF_DIR}/pairing-uri.txt"

echo ""
echo "=========================================================="
echo " PiMapper Hotspot Ativo!"
echo " SSID:  ${SSID}"
echo " Senha: ${PASSWORD}"
echo " IP:    192.168.4.1:${PORT} (ou http://pimapper.local:${PORT})"
echo " Token: ${TOKEN}"
echo " QR:    ${QR_URI}"
echo "=========================================================="
if command -v qrencode >/dev/null 2>&1; then
  qrencode -t ANSIUTF8 "${QR_URI}" || true
fi
