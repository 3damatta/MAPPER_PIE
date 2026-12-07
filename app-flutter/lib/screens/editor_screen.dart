import 'package:flutter/material.dart';

import '../models/protocol_models.dart';
import '../state/app_state.dart';

class EditorScreen extends StatefulWidget {
  final PiMapperState state;
  const EditorScreen({super.key, required this.state});

  @override
  State<EditorScreen> createState() => _EditorScreenState();
}

class _EditorScreenState extends State<EditorScreen> {
  int? _draggingVertexIndex;
  Vec2D? _loupeCanvasPos;
  bool _panMode = false;

  @override
  Widget build(BuildContext context) {
    final st = widget.state;
    final selected = st.selectedSurface;

    return Row(
      children: [
        // Área principal: barra de ferramentas + Canvas 16:9 interativo
        Expanded(
          flex: 3,
          child: Column(
            children: [
              _buildToolbar(st),
              Expanded(
                child: Container(
                  color: const Color(0xFF0A0C10),
                  padding: const EdgeInsets.all(12),
                  child: Center(
                    child: AspectRatio(
                      aspectRatio: st.project.canvasWidth / st.project.canvasHeight,
                      child: LayoutBuilder(
                        builder: (context, constraints) {
                          final size = Size(constraints.maxWidth, constraints.maxHeight);
                          return Stack(
                            children: [
                              InteractiveViewer(
                                panEnabled: _panMode,
                                scaleEnabled: _panMode,
                                minScale: 0.75,
                                maxScale: 4.0,
                                child: GestureDetector(
                                  onPanStart: _panMode ? null : (d) => _onPanStart(d.localPosition, size),
                                  onPanUpdate: _panMode ? null : (d) => _onPanUpdate(d.localPosition, size),
                                  onPanEnd: _panMode ? null : (_) => _onPanEnd(),
                                  child: CustomPaint(
                                    size: size,
                                    painter: _MappingCanvasPainter(
                                      project: st.project,
                                      selectedId: st.selectedSurfaceId,
                                      activeVertexIndex: _draggingVertexIndex,
                                    ),
                                  ),
                                ),
                              ),
                              // Lupa de precisão exibida no canto superior esquerdo durante arraste de vértice
                              if (_loupeCanvasPos != null)
                                Positioned(
                                  left: 10,
                                  top: 10,
                                  child: Container(
                                    padding: const EdgeInsets.symmetric(horizontal: 10, vertical: 6),
                                    decoration: BoxDecoration(
                                      color: Colors.black87,
                                      border: Border.all(color: Colors.cyanAccent),
                                      borderRadius: BorderRadius.circular(8),
                                    ),
                                    child: Text(
                                      'Lupa • V${_draggingVertexIndex ?? 0}: '
                                      '(${_loupeCanvasPos!.x.toStringAsFixed(1)}, '
                                      '${_loupeCanvasPos!.y.toStringAsFixed(1)}) px',
                                      style: const TextStyle(
                                          color: Colors.cyanAccent, fontWeight: FontWeight.w600, fontSize: 12),
                                    ),
                                  ),
                                ),
                            ],
                          );
                        },
                      ),
                    ),
                  ),
                ),
              ),
            ],
          ),
        ),
        // Painel lateral direito: camadas, propriedades, vídeo e reprodução
        Container(
          width: 280,
          decoration: const BoxDecoration(
            color: Color(0xFF141821),
            border: Border(left: BorderSide(color: Color(0xFF262D3D))),
          ),
          child: ListView(
            padding: const EdgeInsets.all(12),
            children: [
              _buildPlaybackCard(st),
              const SizedBox(height: 10),
              _buildLayersCard(st),
              const SizedBox(height: 10),
              if (selected != null) _buildPropertiesCard(st, selected),
            ],
          ),
        ),
      ],
    );
  }

  Widget _buildToolbar(PiMapperState st) {
    return Container(
      height: 48,
      padding: const EdgeInsets.symmetric(horizontal: 10),
      decoration: const BoxDecoration(
        color: Color(0xFF141821),
        border: Border(bottom: BorderSide(color: Color(0xFF262D3D))),
      ),
      child: ListView(
        scrollDirection: Axis.horizontal,
        children: [
          PopupMenuButton<SurfaceType>(
            tooltip: 'Adicionar superfície',
            onSelected: (t) => st.addSurface(t, gridCols: 3, gridRows: 2),
            itemBuilder: (_) => const [
              PopupMenuItem(value: SurfaceType.quad, child: Text('Quadrilátero (Quad)')),
              PopupMenuItem(value: SurfaceType.triangle, child: Text('Triângulo')),
              PopupMenuItem(value: SurfaceType.gridWarp, child: Text('Grid Warp 3×2')),
              PopupMenuItem(value: SurfaceType.hexagon, child: Text('Hexágono')),
              PopupMenuItem(value: SurfaceType.circle, child: Text('Círculo')),
            ],
            child: const Padding(
              padding: EdgeInsets.symmetric(horizontal: 8),
              child: Row(children: [Icon(Icons.add_box_outlined, size: 18), SizedBox(width: 4), Text('Superfície')]),
            ),
          ),
          IconButton(
            tooltip: 'Desfazer',
            onPressed: st.canUndo ? st.undo : null,
            icon: const Icon(Icons.undo, size: 18),
          ),
          IconButton(
            tooltip: 'Refazer',
            onPressed: st.canRedo ? st.redo : null,
            icon: const Icon(Icons.redo, size: 18),
          ),
          FilterChip(
            label: const Text('Snap 10px', style: TextStyle(fontSize: 12)),
            selected: st.snapEnabled,
            onSelected: (_) => st.toggleSnap(),
          ),
          const SizedBox(width: 6),
          FilterChip(
            label: const Text('Zoom/Pan', style: TextStyle(fontSize: 12)),
            selected: _panMode,
            onSelected: (v) => setState(() => _panMode = v),
          ),
          const SizedBox(width: 6),
          IconButton(
            tooltip: 'Rotacionar +5°',
            onPressed: () => st.scaleOrRotateSelectedSurface(angleDeg: 5),
            icon: const Icon(Icons.rotate_right, size: 18),
          ),
          IconButton(
            tooltip: 'Escalar +5%',
            onPressed: () => st.scaleOrRotateSelectedSurface(scaleFactor: 1.05),
            icon: const Icon(Icons.zoom_in, size: 18),
          ),
          IconButton(
            tooltip: 'Escalar -5%',
            onPressed: () => st.scaleOrRotateSelectedSurface(scaleFactor: 0.95),
            icon: const Icon(Icons.zoom_out, size: 18),
          ),
          IconButton(
            tooltip: 'Remover superfície',
            onPressed: st.selectedSurface != null ? st.removeSelectedSurface : null,
            icon: const Icon(Icons.delete_outline, color: Colors.redAccent, size: 18),
          ),
        ],
      ),
    );
  }

  Widget _buildPlaybackCard(PiMapperState st) {
    return Card(
      child: Padding(
        padding: const EdgeInsets.all(10),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            const Text('Reprodução', style: TextStyle(fontWeight: FontWeight.w600)),
            const SizedBox(height: 6),
            Row(
              mainAxisAlignment: MainAxisAlignment.spaceEvenly,
              children: [
                IconButton.filledTonal(
                  tooltip: 'Reproduzir',
                  onPressed: () => st.sendPlayback('play'),
                  icon: const Icon(Icons.play_arrow),
                ),
                IconButton.filledTonal(
                  tooltip: 'Pausar',
                  onPressed: () => st.sendPlayback('pause'),
                  icon: const Icon(Icons.pause),
                ),
                IconButton.filledTonal(
                  tooltip: 'Parar',
                  onPressed: () => st.sendPlayback('stop'),
                  icon: const Icon(Icons.stop),
                ),
                IconButton.filledTonal(
                  tooltip: 'Grade de alinhamento',
                  onPressed: () => st.setTestPattern(
                    st.testPattern == TestPatternMode.grid ? TestPatternMode.off : TestPatternMode.grid,
                  ),
                  icon: Icon(
                    Icons.grid_on,
                    color: st.testPattern == TestPatternMode.grid ? Colors.amber : null,
                  ),
                ),
              ],
            ),
          ],
        ),
      ),
    );
  }

  Widget _buildLayersCard(PiMapperState st) {
    return Card(
      child: Padding(
        padding: const EdgeInsets.all(10),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Text('Camadas (${st.project.surfaces.length})',
                style: const TextStyle(fontWeight: FontWeight.w600)),
            const SizedBox(height: 6),
            for (final s in st.project.surfaces)
              ListTile(
                dense: true,
                contentPadding: const EdgeInsets.symmetric(horizontal: 6),
                selected: s.id == st.selectedSurfaceId,
                selectedTileColor: Colors.blueAccent.withValues(alpha: 0.2),
                title: Text(s.name, style: const TextStyle(fontSize: 13)),
                subtitle: Text(
                  s.sourcePath.isEmpty ? surfaceTypeToWire(s.type) : s.sourcePath,
                  style: const TextStyle(fontSize: 11, color: Colors.white60),
                ),
                trailing: Text('L${s.layer}', style: const TextStyle(fontSize: 11)),
                onTap: () => st.selectSurface(s.id),
              ),
          ],
        ),
      ),
    );
  }

  Widget _buildPropertiesCard(PiMapperState st, MappedSurface s) {
    final videoNames = ['', ...st.remoteVideos.map((v) => v.name)];
    final currentVideo = videoNames.contains(s.sourcePath) ? s.sourcePath : '';

    return Card(
      child: Padding(
        padding: const EdgeInsets.all(10),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Text('Propriedades: ${s.name}', style: const TextStyle(fontWeight: FontWeight.w600)),
            const SizedBox(height: 8),
            DropdownButtonFormField<String>(
              initialValue: currentVideo,
              isExpanded: true,
              decoration: const InputDecoration(
                labelText: 'Vídeo no Pi',
                border: OutlineInputBorder(),
                isDense: true,
              ),
              items: videoNames
                  .map((v) => DropdownMenuItem(
                        value: v,
                        child: Text(v.isEmpty ? '(Nenhum / Grade)' : v, overflow: TextOverflow.ellipsis),
                      ))
                  .toList(),
              onChanged: (v) {
                if (v == null) return;
                st.updateSelectedSurfaceProps(
                  sourceType: v.isEmpty ? SourceType.none : SourceType.video,
                  sourcePath: v,
                );
              },
            ),
            const SizedBox(height: 8),
            Text('Opacidade: ${(s.opacity * 100).round()}%', style: const TextStyle(fontSize: 12)),
            Slider(
              value: s.opacity,
              onChanged: (v) => st.updateSelectedSurfaceProps(opacity: v),
            ),
            Text('Brilho: ${(s.brightness * 100).round()}%', style: const TextStyle(fontSize: 12)),
            Slider(
              value: s.brightness,
              min: 0.0,
              max: 2.0,
              onChanged: (v) => st.updateSelectedSurfaceProps(brightness: v),
            ),
            SwitchListTile(
              dense: true,
              contentPadding: EdgeInsets.zero,
              title: const Text('Loop contínuo', style: TextStyle(fontSize: 12)),
              value: s.loop,
              onChanged: (v) => st.updateSelectedSurfaceProps(loop: v),
            ),
            SwitchListTile(
              dense: true,
              contentPadding: EdgeInsets.zero,
              title: const Text('Perspectiva (Homografia)', style: TextStyle(fontSize: 12)),
              value: s.perspectiveWarp,
              onChanged: (v) => st.updateSelectedSurfaceProps(perspectiveWarp: v),
            ),
            Wrap(
              spacing: 6,
              runSpacing: 6,
              children: [
                OutlinedButton(
                  onPressed: () => st.updateSelectedSurfaceProps(layer: s.layer - 1),
                  child: const Text('Camada -'),
                ),
                OutlinedButton(
                  onPressed: () => st.updateSelectedSurfaceProps(layer: s.layer + 1),
                  child: const Text('Camada +'),
                ),
              ],
            ),
          ],
        ),
      ),
    );
  }

  Vec2D _screenToCanvas(Offset pos, Size size) {
    final sx = widget.state.project.canvasWidth / size.width;
    final sy = widget.state.project.canvasHeight / size.height;
    return Vec2D(pos.dx * sx, pos.dy * sy);
  }

  void _onPanStart(Offset localPos, Size size) {
    final selected = widget.state.selectedSurface;
    if (selected == null) return;
    final canvasPt = _screenToCanvas(localPos, size);
    int? bestIdx;
    double bestDist = 48.0; // raio de toque confortável em pixels do canvas
    for (int i = 0; i < selected.vertices.length; i++) {
      final v = selected.vertices[i];
      final dist = (Offset(v.x, v.y) - Offset(canvasPt.x, canvasPt.y)).distance;
      if (dist < bestDist) {
        bestDist = dist;
        bestIdx = i;
      }
    }
    if (bestIdx != null) {
      widget.state.beginVertexDrag();
      setState(() {
        _draggingVertexIndex = bestIdx;
        _loupeCanvasPos = selected.vertices[bestIdx!];
      });
    }
  }

  void _onPanUpdate(Offset localPos, Size size) {
    final idx = _draggingVertexIndex;
    final selected = widget.state.selectedSurface;
    if (idx == null || selected == null) return;
    final pt = _screenToCanvas(localPos, size);
    widget.state.updateVertexLive(selected.id, idx, pt);
    setState(() => _loupeCanvasPos = pt);
  }

  void _onPanEnd() {
    setState(() {
      _draggingVertexIndex = null;
      _loupeCanvasPos = null;
    });
  }
}

class _MappingCanvasPainter extends CustomPainter {
  final MapperProject project;
  final String? selectedId;
  final int? activeVertexIndex;

  _MappingCanvasPainter({
    required this.project,
    required this.selectedId,
    required this.activeVertexIndex,
  });

  @override
  void paint(Canvas canvas, Size size) {
    // Fundo do canvas 16:9 com grade sutil
    canvas.drawRect(Offset.zero & size, Paint()..color = const Color(0xFF10141D));
    final gridPaint = Paint()
      ..color = Colors.white10
      ..strokeWidth = 1;
    for (int i = 1; i < 16; i++) {
      final x = size.width * (i / 16);
      canvas.drawLine(Offset(x, 0), Offset(x, size.height), gridPaint);
    }
    for (int j = 1; j < 9; j++) {
      final y = size.height * (j / 9);
      canvas.drawLine(Offset(0, y), Offset(size.width, y), gridPaint);
    }

    final sx = size.width / project.canvasWidth;
    final sy = size.height / project.canvasHeight;

    for (final s in project.surfaces) {
      if (!s.visible || s.vertices.isEmpty) continue;
      final isSel = s.id == selectedId;
      final pts = s.vertices.map((v) => Offset(v.x * sx, v.y * sy)).toList();

      final path = Path();
      if (s.type == SurfaceType.hexagon && pts.length >= 7) {
        path.moveTo(pts[1].dx, pts[1].dy);
        for (int i = 2; i <= 6; i++) {
          path.lineTo(pts[i].dx, pts[i].dy);
        }
        path.close();
      } else {
        path.moveTo(pts.first.dx, pts.first.dy);
        for (int i = 1; i < pts.length; i++) {
          path.lineTo(pts[i].dx, pts[i].dy);
        }
        path.close();
      }

      canvas.drawPath(
        path,
        Paint()
          ..color = (isSel ? Colors.cyanAccent : Colors.blueGrey).withValues(alpha: 0.22 * s.opacity)
          ..style = PaintingStyle.fill,
      );
      canvas.drawPath(
        path,
        Paint()
          ..color = isSel ? Colors.cyanAccent : Colors.white54
          ..strokeWidth = isSel ? 2.2 : 1.2
          ..style = PaintingStyle.stroke,
      );

      if (isSel) {
        for (int i = 0; i < pts.length; i++) {
          final active = i == activeVertexIndex;
          canvas.drawCircle(
            pts[i],
            active ? 9 : 6,
            Paint()..color = active ? Colors.amber : Colors.cyanAccent,
          );
          canvas.drawCircle(
            pts[i],
            active ? 9 : 6,
            Paint()
              ..color = Colors.black
              ..strokeWidth = 1.5
              ..style = PaintingStyle.stroke,
          );
        }
      }
    }
  }

  @override
  bool shouldRepaint(covariant _MappingCanvasPainter oldDelegate) => true;
}
