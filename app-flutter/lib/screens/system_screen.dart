import 'package:flutter/material.dart';

import '../models/protocol_models.dart';
import '../state/app_state.dart';

class SystemScreen extends StatelessWidget {
  final PiMapperState state;
  const SystemScreen({super.key, required this.state});

  @override
  Widget build(BuildContext context) {
    final s = state.piStatus;

    return ListView(
      padding: const EdgeInsets.all(20),
      children: [
        Row(
          mainAxisAlignment: MainAxisAlignment.spaceBetween,
          children: [
            const Text('Sistema e Diagnóstico — Raspberry Pi 3 B+',
                style: TextStyle(fontSize: 20, fontWeight: FontWeight.bold)),
            OutlinedButton.icon(
              onPressed: state.refreshStatus,
              icon: const Icon(Icons.refresh),
              label: const Text('Atualizar'),
            ),
          ],
        ),
        const SizedBox(height: 12),
        Wrap(
          spacing: 12,
          runSpacing: 12,
          children: [
            _metricCard('FPS Player', '${s.fps.toStringAsFixed(1)} fps', Icons.speed),
            _metricCard('CPU', '${s.cpuPercent.toStringAsFixed(1)}%', Icons.memory),
            _metricCard('Temperatura', '${s.tempCelsius.toStringAsFixed(1)} °C', Icons.thermostat),
            _metricCard('RAM Usada', '${s.ramUsedMb} MB', Icons.storage),
            _metricCard('Disco Livre', '${s.freeDiskGb.toStringAsFixed(2)} GB', Icons.sd_card),
            _metricCard('Latência WS', state.latencyMs != null ? '${state.latencyMs} ms' : '--',
                Icons.network_ping),
          ],
        ),
        const SizedBox(height: 16),
        Card(
          child: Padding(
            padding: const EdgeInsets.all(16),
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                const Text('Modo de Teste para Alinhamento do Projetor',
                    style: TextStyle(fontWeight: FontWeight.w600)),
                const SizedBox(height: 10),
                SegmentedButton<TestPatternMode>(
                  segments: const [
                    ButtonSegment(value: TestPatternMode.off, label: Text('Desligado')),
                    ButtonSegment(value: TestPatternMode.grid, label: Text('Grade 16×9')),
                    ButtonSegment(value: TestPatternMode.colorBars, label: Text('Barras de Cor')),
                  ],
                  selected: {state.testPattern},
                  onSelectionChanged: (sel) => state.setTestPattern(sel.first),
                ),
              ],
            ),
          ),
        ),
        const SizedBox(height: 16),
        Card(
          child: Padding(
            padding: const EdgeInsets.all(16),
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                const Text('Energia e Controle do Serviço',
                    style: TextStyle(fontWeight: FontWeight.w600)),
                const SizedBox(height: 10),
                Wrap(
                  spacing: 10,
                  runSpacing: 8,
                  children: [
                    FilledButton.tonalIcon(
                      onPressed: () => state.sendSystemAction('restart-app'),
                      icon: const Icon(Icons.restart_alt),
                      label: const Text('Reiniciar Player'),
                    ),
                    FilledButton.tonalIcon(
                      onPressed: () => _confirmAndRun(context, 'Reiniciar Raspberry Pi?', 'reboot'),
                      icon: const Icon(Icons.refresh),
                      label: const Text('Reiniciar Pi'),
                    ),
                    FilledButton.icon(
                      style: FilledButton.styleFrom(backgroundColor: Colors.red.shade700),
                      onPressed: () =>
                          _confirmAndRun(context, 'Desligar Raspberry Pi com segurança?', 'shutdown'),
                      icon: const Icon(Icons.power_settings_new),
                      label: const Text('Desligar Pi'),
                    ),
                  ],
                ),
              ],
            ),
          ),
        ),
      ],
    );
  }

  Widget _metricCard(String title, String value, IconData icon) {
    return SizedBox(
      width: 170,
      child: Card(
        child: Padding(
          padding: const EdgeInsets.all(14),
          child: Column(
            crossAxisAlignment: CrossAxisAlignment.start,
            children: [
              Icon(icon, color: Colors.cyanAccent, size: 20),
              const SizedBox(height: 8),
              Text(title, style: const TextStyle(color: Colors.white60, fontSize: 12)),
              Text(value, style: const TextStyle(fontSize: 18, fontWeight: FontWeight.bold)),
            ],
          ),
        ),
      ),
    );
  }

  Future<void> _confirmAndRun(BuildContext context, String msg, String action) async {
    final ok = await showDialog<bool>(
      context: context,
      builder: (ctx) => AlertDialog(
        title: const Text('Confirmar ação'),
        content: Text(msg),
        actions: [
          TextButton(onPressed: () => Navigator.pop(ctx, false), child: const Text('Cancelar')),
          FilledButton(onPressed: () => Navigator.pop(ctx, true), child: const Text('Confirmar')),
        ],
      ),
    );
    if (ok == true) {
      await state.sendSystemAction(action);
    }
  }
}
