# PiMapper App (Flutter — Android / iOS)

Aplicativo mobile em tema escuro (português do Brasil, otimizado para paisagem) para controlar o Raspberry Pi 3 B+ via hotspot Wi-Fi local (sem Bluetooth).

## Funcionalidades
- **Conectar:** Leitura/aplicação de QR URI (`pimapper://connect?...`), conexão direta ao hotspot Wi-Fi do Pi com `WifiNetworkSpecifier` + `bindProcessToNetwork` (Android 10+ via `MainActivity.kt`), descoberta mDNS (`_pimapper._tcp`) e reconexão automática (< 5 s).
- **Editor de Mapeamento:** Canvas 16:9 interativo com `Quadrilátero`, `Triângulo`, `Grid Warp NxM`, `Hexágono` e `Círculo`, arraste de vértices em tempo real (throttling ~30 msgs/s), lupa de precisão, snap 10 px, zoom/pan, rotação/escala, camadas, opacidade/brilho, loop, crop UV e Desfazer/Refazer.
- **Vídeos:** Envio de vídeos ao Pi com chunks de 1 MB (`Content-Range`), progresso, velocidade (MB/s), cancelamento, retomada, validação SHA-256 e perfis de transcodificação H.264 HW (`720p30` e `1080p30`, `+faststart`).
- **Projetos e Sistema:** Salvar/carregar/exportar/importar JSON, telemetria em tempo real (CPU, temperatura, RAM, disco, FPS), modo de teste (grade / barras) e reiniciar/desligar o Pi.

## Como Compilar o APK (Android API 26+)

```bash
cd app-flutter
flutter pub get
flutter analyze
flutter test
flutter build apk --release
```

## Testes Unitários e de Integração (com Pi Simulado)
A suíte de testes inclui um servidor mock completo ([test/mock_pi_server.dart](test/mock_pi_server.dart)) que simula a API REST, o upload resumível com SHA-256 e o WebSocket do Raspberry Pi:

```bash
cd app-flutter
flutter test --reporter expanded
```
