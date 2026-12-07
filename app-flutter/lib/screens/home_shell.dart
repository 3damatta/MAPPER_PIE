import 'package:flutter/material.dart';

import '../services/pi_ws_client.dart';
import '../state/app_state.dart';
import 'connect_screen.dart';
import 'editor_screen.dart';
import 'projects_screen.dart';
import 'system_screen.dart';
import 'videos_screen.dart';

class HomeShell extends StatefulWidget {
  final PiMapperState state;
  const HomeShell({super.key, required this.state});

  @override
  State<HomeShell> createState() => _HomeShellState();
}

class _HomeShellState extends State<HomeShell> {
  int _index = 1; // Abre direto no Editor de Mapeamento

  @override
  Widget build(BuildContext context) {
    return AnimatedBuilder(
      animation: widget.state,
      builder: (context, _) {
        final st = widget.state;
        final statusColor = switch (st.wsStatus) {
          WsConnectionStatus.connected => Colors.greenAccent,
          WsConnectionStatus.connecting => Colors.amber,
          WsConnectionStatus.disconnected => Colors.redAccent,
        };
        final statusLabel = switch (st.wsStatus) {
          WsConnectionStatus.connected =>
            'Conectado (${st.pairing.host})${st.latencyMs != null ? ' • ${st.latencyMs} ms' : ''}',
          WsConnectionStatus.connecting => 'Conectando...',
          WsConnectionStatus.disconnected => 'Desconectado',
        };

        final pages = [
          ConnectScreen(state: st),
          EditorScreen(state: st),
          VideosScreen(state: st),
          ProjectsScreen(state: st),
          SystemScreen(state: st),
        ];

        final isWide = MediaQuery.of(context).size.width >= 640;

        return Scaffold(
          appBar: AppBar(
            toolbarHeight: 44,
            title: const Text('PiMapper Control', style: TextStyle(fontSize: 16)),
            actions: [
              Padding(
                padding: const EdgeInsets.symmetric(horizontal: 14),
                child: Row(
                  children: [
                    Icon(Icons.circle, size: 10, color: statusColor),
                    const SizedBox(width: 6),
                    Text(statusLabel, style: const TextStyle(fontSize: 12)),
                  ],
                ),
              ),
            ],
          ),
          body: isWide
              ? Row(
                  children: [
                    NavigationRail(
                      selectedIndex: _index,
                      onDestinationSelected: (i) => setState(() => _index = i),
                      labelType: NavigationRailLabelType.all,
                      destinations: const [
                        NavigationRailDestination(icon: Icon(Icons.wifi), label: Text('Conectar')),
                        NavigationRailDestination(icon: Icon(Icons.polyline), label: Text('Editor')),
                        NavigationRailDestination(icon: Icon(Icons.video_library), label: Text('Vídeos')),
                        NavigationRailDestination(icon: Icon(Icons.folder), label: Text('Projetos')),
                        NavigationRailDestination(icon: Icon(Icons.settings), label: Text('Sistema')),
                      ],
                    ),
                    const VerticalDivider(width: 1),
                    Expanded(child: pages[_index]),
                  ],
                )
              : pages[_index],
          bottomNavigationBar: isWide
              ? null
              : NavigationBar(
                  height: 60,
                  selectedIndex: _index,
                  onDestinationSelected: (i) => setState(() => _index = i),
                  destinations: const [
                    NavigationDestination(icon: Icon(Icons.wifi), label: 'Conectar'),
                    NavigationDestination(icon: Icon(Icons.polyline), label: 'Editor'),
                    NavigationDestination(icon: Icon(Icons.video_library), label: 'Vídeos'),
                    NavigationDestination(icon: Icon(Icons.folder), label: 'Projetos'),
                    NavigationDestination(icon: Icon(Icons.settings), label: 'Sistema'),
                  ],
                ),
        );
      },
    );
  }
}
