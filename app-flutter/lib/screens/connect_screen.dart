import 'package:flutter/material.dart';

import '../models/protocol_models.dart';
import '../services/pi_ws_client.dart';
import '../state/app_state.dart';

class ConnectScreen extends StatefulWidget {
  final PiMapperState state;
  const ConnectScreen({super.key, required this.state});

  @override
  State<ConnectScreen> createState() => _ConnectScreenState();
}

class _ConnectScreenState extends State<ConnectScreen> {
  late final TextEditingController _ssidCtrl;
  late final TextEditingController _passCtrl;
  late final TextEditingController _hostCtrl;
  late final TextEditingController _portCtrl;
  late final TextEditingController _tokenCtrl;
  final TextEditingController _qrCtrl = TextEditingController();

  @override
  void initState() {
    super.initState();
    final p = widget.state.pairing;
    _ssidCtrl = TextEditingController(text: p.ssid);
    _passCtrl = TextEditingController(text: p.password);
    _hostCtrl = TextEditingController(text: p.host);
    _portCtrl = TextEditingController(text: '${p.port}');
    _tokenCtrl = TextEditingController(text: p.token);
  }

  @override
  void dispose() {
    _ssidCtrl.dispose();
    _passCtrl.dispose();
    _hostCtrl.dispose();
    _portCtrl.dispose();
    _tokenCtrl.dispose();
    _qrCtrl.dispose();
    super.dispose();
  }

  void _syncControllersFromState() {
    final p = widget.state.pairing;
    _ssidCtrl.text = p.ssid;
    _passCtrl.text = p.password;
    _hostCtrl.text = p.host;
    _portCtrl.text = '${p.port}';
    _tokenCtrl.text = p.token;
  }

  @override
  Widget build(BuildContext context) {
    final st = widget.state;
    final connected = st.wsStatus == WsConnectionStatus.connected;

    return ListView(
      padding: const EdgeInsets.all(20),
      children: [
        const Text('Conexão Local com Raspberry Pi 3 B+',
            style: TextStyle(fontSize: 20, fontWeight: FontWeight.bold)),
        const SizedBox(height: 6),
        const Text(
          'Conecte-se ao hotspot Wi-Fi do Raspberry Pi (sem Bluetooth). '
          'No Android 10+, o app vincula o tráfego à rede do Pi mesmo sem internet.',
          style: TextStyle(color: Colors.white70),
        ),
        const SizedBox(height: 16),
        Card(
          child: Padding(
            padding: const EdgeInsets.all(16),
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                const Text('Pareamento por QR Code (URI pimapper://connect)',
                    style: TextStyle(fontWeight: FontWeight.w600)),
                const SizedBox(height: 8),
                Row(
                  children: [
                    Expanded(
                      child: TextField(
                        controller: _qrCtrl,
                        decoration: const InputDecoration(
                          hintText: 'pimapper://connect?ssid=PiMapper&pass=...&host=192.168.4.1&port=8080&token=...',
                          border: OutlineInputBorder(),
                          isDense: true,
                        ),
                      ),
                    ),
                    const SizedBox(width: 8),
                    FilledButton.icon(
                      onPressed: () async {
                        final ok = await st.applyQrAndConnect(_qrCtrl.text);
                        if (ok) _syncControllersFromState();
                      },
                      icon: const Icon(Icons.qr_code_scanner),
                      label: const Text('Aplicar QR'),
                    ),
                  ],
                ),
              ],
            ),
          ),
        ),
        const SizedBox(height: 12),
        Card(
          child: Padding(
            padding: const EdgeInsets.all(16),
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                const Text('Configuração Manual / Descoberta mDNS',
                    style: TextStyle(fontWeight: FontWeight.w600)),
                const SizedBox(height: 12),
                Wrap(
                  spacing: 12,
                  runSpacing: 12,
                  children: [
                    SizedBox(
                      width: 220,
                      child: TextField(
                        controller: _ssidCtrl,
                        decoration: const InputDecoration(
                            labelText: 'SSID do Hotspot', border: OutlineInputBorder(), isDense: true),
                      ),
                    ),
                    SizedBox(
                      width: 220,
                      child: TextField(
                        controller: _passCtrl,
                        obscureText: true,
                        decoration: const InputDecoration(
                            labelText: 'Senha WPA2', border: OutlineInputBorder(), isDense: true),
                      ),
                    ),
                    SizedBox(
                      width: 180,
                      child: TextField(
                        controller: _hostCtrl,
                        decoration: const InputDecoration(
                            labelText: 'IP ou Host (mDNS)', border: OutlineInputBorder(), isDense: true),
                      ),
                    ),
                    SizedBox(
                      width: 100,
                      child: TextField(
                        controller: _portCtrl,
                        keyboardType: TextInputType.number,
                        decoration: const InputDecoration(
                            labelText: 'Porta', border: OutlineInputBorder(), isDense: true),
                      ),
                    ),
                    SizedBox(
                      width: 300,
                      child: TextField(
                        controller: _tokenCtrl,
                        obscureText: true,
                        decoration: const InputDecoration(
                            labelText: 'Token de Pareamento', border: OutlineInputBorder(), isDense: true),
                      ),
                    ),
                  ],
                ),
                const SizedBox(height: 14),
                Wrap(
                  spacing: 10,
                  runSpacing: 8,
                  children: [
                    FilledButton.icon(
                      onPressed: connected
                          ? st.disconnect
                          : () {
                              st.updatePairing(PairingConfig(
                                ssid: _ssidCtrl.text.trim(),
                                password: _passCtrl.text.trim(),
                                host: _hostCtrl.text.trim().isEmpty ? '192.168.4.1' : _hostCtrl.text.trim(),
                                port: int.tryParse(_portCtrl.text.trim()) ?? 8080,
                                token: _tokenCtrl.text.trim(),
                              ));
                              st.connect();
                            },
                      icon: Icon(connected ? Icons.link_off : Icons.wifi),
                      label: Text(connected ? 'Desconectar' : 'Conectar ao Pi'),
                    ),
                    OutlinedButton.icon(
                      onPressed: () async {
                        await st.discoverAndFillHost();
                        _syncControllersFromState();
                      },
                      icon: const Icon(Icons.radar),
                      label: const Text('Descobrir via mDNS'),
                    ),
                  ],
                ),
                if (st.lastError != null) ...[
                  const SizedBox(height: 10),
                  Text(st.lastError!, style: const TextStyle(color: Colors.redAccent)),
                ],
              ],
            ),
          ),
        ),
      ],
    );
  }
}
