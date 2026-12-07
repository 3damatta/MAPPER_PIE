# Checklist de Testes Manuais e Medições no Hardware (Raspberry Pi 3 B+)

Este documento consolida o roteiro de validação em bancada no **Raspberry Pi 3 Model B+** e no smartphone Android/iOS, cobrindo todos os critérios de aceite das Fases 1 a 4.

---

## 1. Critérios de Aceite

| Categoria | Critério de Aceite | Meta | Resultado Medido |
| :--- | :--- | :---: | :---: |
| **Boot** | Tempo do power-on até vídeo projetando no HDMI | **< 25 s** | _[registrar]_ |
| **CPU** | Média com 1 vídeo 720p30 em 2+ superfícies + hotspot/servidor ativos | **< 50%** | _[registrar]_ |
| **RAM** | RAM total usada (SO + player + servidor + hotspot) | **< 250 MB** | _[registrar]_ |
| **FPS** | Reprodução contínua por 30 min sem quedas de frame | **30,0 fps (0 drops)** | _[registrar]_ |
| **Binário** | Redução de tamanho em relação ao `ofxPiMapper` original (~12–18 MB) | **< 1,5 MB (> 85%)** | _[registrar]_ |
| **Upload** | Envio de vídeo de 50 MB a 3 m de distância (5 GHz) | **< 15 s (> 3,3 MB/s)** | _[registrar]_ |
| **Latência** | Edição de vértice no celular → atualização na projeção | **< 100 ms** | _[registrar]_ |
| **Reconexão** | Reconexão automática do app após queda momentânea do Wi-Fi | **< 5 s** | _[registrar]_ |

---

## 2. Medição de Throughput de Upload (20 MB, 50 MB, 200 MB)

Com o celular (ou notebook) conectado ao hotspot `PiMapper-*` a **3 metros** de distância, execute:

```bash
TOKEN=$(ssh pi@192.168.4.1 'cat /etc/pimapper/token')

for SIZE_MB in 20 50 200; do
  dd if=/dev/urandom of=/tmp/test_${SIZE_MB}m.mp4 bs=1M count=${SIZE_MB} status=none
  SHA=$(sha256sum /tmp/test_${SIZE_MB}m.mp4 | awk '{print $1}')
  TOTAL=$(stat -c%s /tmp/test_${SIZE_MB}m.mp4)
  T0=$(date +%s.%N)
  curl -fsS -X PUT "http://192.168.4.1:8080/api/videos/test_${SIZE_MB}m.mp4" \
    -H "Authorization: Bearer ${TOKEN}" \
    -H "Content-Range: bytes 0-$((TOTAL-1))/${TOTAL}" \
    -H "X-Content-SHA256: ${SHA}" \
    --data-binary @/tmp/test_${SIZE_MB}m.mp4 > /dev/null
  T1=$(date +%s.%N)
  echo "${SIZE_MB} MB: $(awk "BEGIN {dt=${T1}-${T0}; printf \"%.2fs (%.2f MB/s)\", dt, ${SIZE_MB}/dt}")"
done
```

---

## 3. Teste de Estabilidade 30 Minutos (Player + Hotspot + Servidor)

No Raspberry Pi 3 B+, com 1 vídeo H.264 720p30 mapeado em 2+ superfícies:

```bash
# Terminal 1: benchmark de FPS por 30 minutos (1800 s)
sudo systemctl stop pimapper.service
/usr/local/bin/pimapper --benchmark 1800

# Terminal 2: telemetria de CPU, RAM, Temperatura e Throttling a cada 5 s
echo "ts,cpu_pct,ram_mb,app_rss_mb,temp_c,throttled" > /tmp/stress_30min.csv
for i in $(seq 1 360); do
  TS=$(date +%H:%M:%S)
  CPU=$(top -bn1 | awk '/^%Cpu/ {print 100 - $8}')
  RAM=$(free -m | awk '/^Mem:/ {print $3}')
  RSS=$(ps -C pimapper -o rss= | awk '{s+=$1} END {printf "%.1f", s/1024}')
  TEMP=$(vcgencmd measure_temp | cut -d= -f2 | tr -d "'C")
  THR=$(vcgencmd get_throttled | cut -d= -f2)
  echo "$TS,$CPU,$RAM,$RSS,$TEMP,$THR" >> /tmp/stress_30min.csv
  sleep 5
done
```

---

## 4. Checklist Funcional End-to-End

- [ ] **Boot limpo:** Ligar Pi sem teclado/mouse → hotspot sobe em `192.168.4.1` → projeção HDMI inicia em < 25 s.
- [ ] **Pareamento:** Ler/colar URI de `/etc/pimapper/pairing-uri.txt` no app Flutter → conecta ao Wi-Fi do Pi mesmo sem internet (`bindProcessToNetwork`).
- [ ] **Descoberta mDNS:** Botão "Descobrir via mDNS" resolve `pimapper.local` → `192.168.4.1`.
- [ ] **Upload resumível:** Iniciar envio de vídeo 50 MB → cancelar aos ~40% → clicar "Retomar envio" → finaliza com SHA-256 validado e vídeo listado no Pi.
- [ ] **Editor em tempo real:** Criar `Quad` e `GridWarp 3×2`, arrastar vértices com lupa/snap → projeção acompanha suavemente (< 100 ms), sem quedas de FPS.
- [ ] **Camadas e propriedades:** Alterar opacidade, brilho, loop e trocar vídeo sem vazamento de RAM/CMA.
- [ ] **Reconexão automática:** Desligar e religar Wi-Fi do celular → app reconecta em < 5 s e reconcilia estado via `get_state`.
- [ ] **Backup Web:** Abrir `http://192.168.4.1:8080/` no navegador → autenticar com token → visualizar status e enviar vídeo.
- [ ] **Desligamento seguro:** Botão "Desligar Pi" no app desliga o Raspberry Pi sem corromper o cartão SD.
