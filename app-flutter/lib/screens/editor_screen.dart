import 'package:flutter/material.dart';

import '../models/protocol_models.dart';
import '../state/app_state.dart';

enum _EditorCanvasMode { projection, textureUv }

enum _NudgeTarget { surface, vertex, all }

class EditorScreen extends StatefulWidget {
  final PiMapperState state;
  const EditorScreen({super.key, required this.state});

  @override
  State<EditorScreen> createState() => _EditorScreenState();
}

class _EditorScreenState extends State<EditorScreen> {
  int? _draggingVertexIndex;
  bool _draggingWholeSurface = false;
  Vec2D? _lastDragCanvasPos;
  Vec2D? _loupePos;
  bool _panMode = false;
  int _panelTab = 0; // 0 = Camadas, 1 = Posição, 2 = Vídeo/Crop
  double _nudgeStep = 10.0;
  _EditorCanvasMode _canvasMode = _EditorCanvasMode.projection;
  _NudgeTarget _nudgeTarget = _NudgeTarget.surface;

  @override
  Widget build(BuildContext context) {
    final st = widget.state;

    return LayoutBuilder(
      builder: (context, constraints) {
        final isWide = constraints.maxWidth >= 760;
        final canvasArea = Column(
          children: [
            _buildToolbar(st),
            Expanded(child: _buildCanvasViewport(st)),
          ],
        );

        final inspectorPanel = _buildInspectorPanel(st);

        if (isWide) {
          return Row(
            children: [
              Expanded(child: canvasArea),
              Container(
                width: 320,
                decoration: const BoxDecoration(
                  color: Color(0xFF141821),
                  border: Border(left: BorderSide(color: Color(0xFF262D3D))),
                ),
                child: inspectorPanel,
              ),
            ],
          );
        }

        // Modo celular / tela estreita: Canvas em cima e Painel de Camadas & Posição embaixo
        return Column(
          children: [
            Expanded(flex: 5, child: canvasArea),
            Container(
              height: 290,
              decoration: const BoxDecoration(
                color: Color(0xFF141821),
                border: Border(top: BorderSide(color: Color(0xFF262D3D))),
              ),
              child: inspectorPanel,
            ),
          ],
        );
      },
    );
  }

  Widget _buildCanvasViewport(PiMapperState st) {
    final isUvMode = _canvasMode == _EditorCanvasMode.textureUv;
    return Container(
      color: const Color(0xFF0A0C10),
      padding: const EdgeInsets.all(10),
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
                          selectedVertexIndex: st.selectedVertexIndex,
                          activeVertexIndex: _draggingVertexIndex,
                          textureUvMode: isUvMode,
                        ),
                      ),
                    ),
                  ),
                  if (isUvMode)
                    Positioned(
                      right: 8,
                      top: 8,
                      child: Container(
                        padding: const EdgeInsets.symmetric(horizontal: 8, vertical: 4),
                        decoration: BoxDecoration(
                          color: Colors.deepPurple.withValues(alpha: 0.85),
                          borderRadius: BorderRadius.circular(6),
                        ),
                        child: const Text(
                          'MODO TEXTURA (UV) — Arraste os pontos de recorte',
                          style: TextStyle(fontSize: 11, fontWeight: FontWeight.w600),
                        ),
                      ),
                    ),
                  if (_loupePos != null)
                    Positioned(
                      left: 8,
                      top: 8,
                      child: Container(
                        padding: const EdgeInsets.symmetric(horizontal: 10, vertical: 6),
                        decoration: BoxDecoration(
                          color: Colors.black87,
                          border: Border.all(color: Colors.cyanAccent),
                          borderRadius: BorderRadius.circular(8),
                        ),
                        child: Text(
                          isUvMode
                              ? 'UV • P${_draggingVertexIndex ?? 0}: '
                                  '(${_loupePos!.x.toStringAsFixed(3)}, '
                                  '${_loupePos!.y.toStringAsFixed(3)})'
                              : _draggingWholeSurface
                                  ? 'Movendo camada (${_loupePos!.x.toStringAsFixed(0)}, '
                                      '${_loupePos!.y.toStringAsFixed(0)}) px'
                                  : 'Lupa • V${_draggingVertexIndex ?? 0}: '
                                      '(${_loupePos!.x.toStringAsFixed(1)}, '
                                      '${_loupePos!.y.toStringAsFixed(1)}) px',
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
    );
  }

  Widget _buildToolbar(PiMapperState st) {
    return Container(
      height: 48,
      padding: const EdgeInsets.symmetric(horizontal: 8),
      decoration: const BoxDecoration(
        color: Color(0xFF141821),
        border: Border(bottom: BorderSide(color: Color(0xFF262D3D))),
      ),
      child: ListView(
        scrollDirection: Axis.horizontal,
        children: [
          Center(
            child: SegmentedButton<_EditorCanvasMode>(
              showSelectedIcon: false,
              style: const ButtonStyle(visualDensity: VisualDensity.compact),
              segments: const [
                ButtonSegment(
                    value: _EditorCanvasMode.projection,
                    label: Text('Projeção', style: TextStyle(fontSize: 11))),
                ButtonSegment(
                    value: _EditorCanvasMode.textureUv,
                    label: Text('Textura UV', style: TextStyle(fontSize: 11))),
              ],
              selected: {_canvasMode},
              onSelectionChanged: (sel) => setState(() => _canvasMode = sel.first),
            ),
          ),
          const SizedBox(width: 6),
          PopupMenuButton<SurfaceType>(
            tooltip: 'Adicionar nova camada',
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
              child: Row(children: [
                Icon(Icons.add_box_outlined, size: 18, color: Colors.cyanAccent),
                SizedBox(width: 4),
                Text('Nova Camada', style: TextStyle(fontWeight: FontWeight.w600, fontSize: 12)),
              ]),
            ),
          ),
          IconButton(
            tooltip: 'Desfazer (z)',
            onPressed: st.canUndo ? st.undo : null,
            icon: const Icon(Icons.undo, size: 18),
          ),
          IconButton(
            tooltip: 'Refazer',
            onPressed: st.canRedo ? st.redo : null,
            icon: const Icon(Icons.redo, size: 18),
          ),
          IconButton(
            tooltip: 'Salvar composição no Pi (s)',
            onPressed: () {
              st.saveProjectOnPi(st.project.name);
              ScaffoldMessenger.of(context).showSnackBar(
                SnackBar(content: Text('Projeto "${st.project.name}" enviado para salvar no Pi')),
              );
            },
            icon: const Icon(Icons.save_outlined, size: 18, color: Colors.greenAccent),
          ),
          FilterChip(
            label: const Text('Snap', style: TextStyle(fontSize: 11)),
            selected: st.snapEnabled,
            onSelected: (_) => st.toggleSnap(),
          ),
          const SizedBox(width: 4),
          FilterChip(
            label: const Text('Zoom', style: TextStyle(fontSize: 11)),
            selected: _panMode,
            onSelected: (v) => setState(() => _panMode = v),
          ),
          IconButton(
            tooltip: 'Grade de alinhamento',
            onPressed: () => st.setTestPattern(
              st.testPattern == TestPatternMode.grid ? TestPatternMode.off : TestPatternMode.grid,
            ),
            icon: Icon(
              Icons.grid_on,
              size: 18,
              color: st.testPattern == TestPatternMode.grid ? Colors.amber : null,
            ),
          ),
          IconButton(
            tooltip: 'Play / Pause (SPACE)',
            onPressed: () => st.sendPlayback(st.isPlaying ? 'pause' : 'play'),
            icon: Icon(st.isPlaying ? Icons.pause : Icons.play_arrow, size: 18),
          ),
        ],
      ),
    );
  }

  Widget _buildInspectorPanel(PiMapperState st) {
    final selected = st.selectedSurface;

    return Column(
      children: [
        Padding(
          padding: const EdgeInsets.fromLTRB(8, 8, 8, 4),
          child: SegmentedButton<int>(
            showSelectedIcon: false,
            segments: const [
              ButtonSegment(value: 0, label: Text('Camadas', style: TextStyle(fontSize: 12))),
              ButtonSegment(value: 1, label: Text('Posição', style: TextStyle(fontSize: 12))),
              ButtonSegment(value: 2, label: Text('Vídeo/Crop', style: TextStyle(fontSize: 12))),
            ],
            selected: {_panelTab},
            onSelectionChanged: (sel) => setState(() => _panelTab = sel.first),
          ),
        ),
        const Divider(height: 1),
        Expanded(
          child: switch (_panelTab) {
            0 => _buildLayersTab(st),
            1 => selected == null && _nudgeTarget != _NudgeTarget.all
                ? const Center(child: Text('Selecione uma camada'))
                : _buildPositionTab(st, selected),
            _ => selected == null
                ? const Center(child: Text('Selecione uma camada'))
                : _buildMediaCropTab(st, selected),
          },
        ),
      ],
    );
  }

  Widget _buildLayersTab(PiMapperState st) {
    final ordered = st.project.surfaces.reversed.toList();
    return ListView(
      padding: const EdgeInsets.all(10),
      children: [
        Wrap(
          spacing: 6,
          runSpacing: 6,
          children: [
            FilledButton.tonalIcon(
              onPressed: () => st.addSurface(SurfaceType.quad),
              icon: const Icon(Icons.crop_square, size: 15),
              label: const Text('+ Quad'),
            ),
            FilledButton.tonalIcon(
              onPressed: () => st.addSurface(SurfaceType.triangle),
              icon: const Icon(Icons.change_history, size: 15),
              label: const Text('+ Triângulo'),
            ),
            FilledButton.tonalIcon(
              onPressed: () => st.addSurface(SurfaceType.gridWarp, gridCols: 3, gridRows: 2),
              icon: const Icon(Icons.grid_4x4, size: 15),
              label: const Text('+ Grid'),
            ),
            FilledButton.tonalIcon(
              onPressed: () => st.addSurface(SurfaceType.circle),
              icon: const Icon(Icons.circle_outlined, size: 15),
              label: const Text('+ Círculo'),
            ),
            FilledButton.tonalIcon(
              onPressed: () => st.addSurface(SurfaceType.hexagon),
              icon: const Icon(Icons.hexagon_outlined, size: 15),
              label: const Text('+ Hex'),
            ),
            if (st.selectedSurface != null)
              OutlinedButton.icon(
                onPressed: st.duplicateSelectedSurface,
                icon: const Icon(Icons.copy, size: 15),
                label: const Text('Duplicar'),
              ),
            if (st.project.surfaces.isNotEmpty)
              OutlinedButton.icon(
                onPressed: st.clearComposition,
                icon: const Icon(Icons.layers_clear, size: 15, color: Colors.redAccent),
                label: const Text('Limpar Tudo'),
              ),
          ],
        ),
        const SizedBox(height: 10),
        Text(
          'Ordem na projeção (topo = frente, ${st.project.surfaces.length} camada(s)):',
          style: const TextStyle(fontSize: 12, color: Colors.white70),
        ),
        const SizedBox(height: 6),
        for (final s in ordered)
          Card(
            color: s.id == st.selectedSurfaceId
                ? Colors.cyanAccent.withValues(alpha: 0.14)
                : const Color(0xFF1A202C),
            margin: const EdgeInsets.only(bottom: 6),
            child: ListTile(
              dense: true,
              contentPadding: const EdgeInsets.symmetric(horizontal: 6),
              leading: IconButton(
                tooltip: s.visible ? 'Ocultar camada' : 'Mostrar camada',
                icon: Icon(
                  s.visible ? Icons.visibility : Icons.visibility_off,
                  size: 18,
                  color: s.visible ? Colors.cyanAccent : Colors.white38,
                ),
                onPressed: () => st.toggleSurfaceVisibility(s.id),
              ),
              title: Text(s.name, style: const TextStyle(fontSize: 13, fontWeight: FontWeight.w600)),
              subtitle: Text(
                'L${s.layer + 1} • ${surfaceTypeToWire(s.type)}'
                '${s.sourcePath.isNotEmpty ? ' • ${s.sourcePath}' : ''}',
                style: const TextStyle(fontSize: 11, color: Colors.white60),
                overflow: TextOverflow.ellipsis,
              ),
              trailing: Row(
                mainAxisSize: MainAxisSize.min,
                children: [
                  IconButton(
                    tooltip: 'Trazer para frente (0)',
                    icon: const Icon(Icons.arrow_upward, size: 16),
                    onPressed: () => st.reorderLayer(s.id, 1),
                  ),
                  IconButton(
                    tooltip: 'Enviar para trás (9)',
                    icon: const Icon(Icons.arrow_downward, size: 16),
                    onPressed: () => st.reorderLayer(s.id, -1),
                  ),
                  IconButton(
                    tooltip: 'Remover camada',
                    icon: const Icon(Icons.delete_outline, size: 16, color: Colors.redAccent),
                    onPressed: () {
                      st.selectSurface(s.id);
                      st.removeSelectedSurface();
                    },
                  ),
                ],
              ),
              onTap: () => st.selectSurface(s.id),
            ),
          ),
      ],
    );
  }

  Widget _buildPositionTab(PiMapperState st, MappedSurface? s) {
    return ListView(
      padding: const EdgeInsets.all(10),
      children: [
        // Alvo do movimento (igual ao ofxPiMapper: camada, vértice selecionado ou todas)
        SegmentedButton<_NudgeTarget>(
          showSelectedIcon: false,
          style: const ButtonStyle(visualDensity: VisualDensity.compact),
          segments: const [
            ButtonSegment(value: _NudgeTarget.surface, label: Text('Camada', style: TextStyle(fontSize: 11))),
            ButtonSegment(value: _NudgeTarget.vertex, label: Text('Vértice', style: TextStyle(fontSize: 11))),
            ButtonSegment(value: _NudgeTarget.all, label: Text('Todas', style: TextStyle(fontSize: 11))),
          ],
          selected: {_nudgeTarget},
          onSelectionChanged: (sel) {
            setState(() => _nudgeTarget = sel.first);
            if (sel.first == _NudgeTarget.vertex && st.selectedVertexIndex == null) {
              st.selectVertex(0);
            }
          },
        ),
        if (_nudgeTarget == _NudgeTarget.vertex && s != null) ...[
          const SizedBox(height: 6),
          Row(
            mainAxisAlignment: MainAxisAlignment.center,
            children: [
              IconButton(
                tooltip: 'Vértice anterior (<)',
                onPressed: () => st.cycleVertex(-1),
                icon: const Icon(Icons.chevron_left),
              ),
              Text('Vértice V${st.selectedVertexIndex ?? 0} / ${s.vertices.length}',
                  style: const TextStyle(fontWeight: FontWeight.w600, fontSize: 12)),
              IconButton(
                tooltip: 'Próximo vértice (>)',
                onPressed: () => st.cycleVertex(1),
                icon: const Icon(Icons.chevron_right),
              ),
            ],
          ),
        ],
        const SizedBox(height: 6),
        Row(
          children: [
            const Text('Passo:', style: TextStyle(fontSize: 12)),
            const SizedBox(width: 6),
            for (final step in const [1.0, 10.0, 50.0]) ...[
              ChoiceChip(
                label: Text('${step.toInt()}px', style: const TextStyle(fontSize: 11)),
                selected: _nudgeStep == step,
                onSelected: (_) => setState(() => _nudgeStep = step),
              ),
              const SizedBox(width: 4),
            ],
          ],
        ),
        const SizedBox(height: 6),
        Center(
          child: Column(
            children: [
              IconButton.filledTonal(
                onPressed: () => _applyNudge(st, 0, -_nudgeStep),
                icon: const Icon(Icons.keyboard_arrow_up),
              ),
              Row(
                mainAxisSize: MainAxisSize.min,
                children: [
                  IconButton.filledTonal(
                    onPressed: () => _applyNudge(st, -_nudgeStep, 0),
                    icon: const Icon(Icons.keyboard_arrow_left),
                  ),
                  const SizedBox(width: 8),
                  IconButton.filledTonal(
                    tooltip: 'Centralizar',
                    onPressed: st.centerSelectedSurface,
                    icon: const Icon(Icons.center_focus_strong),
                  ),
                  const SizedBox(width: 8),
                  IconButton.filledTonal(
                    onPressed: () => _applyNudge(st, _nudgeStep, 0),
                    icon: const Icon(Icons.keyboard_arrow_right),
                  ),
                ],
              ),
              IconButton.filledTonal(
                onPressed: () => _applyNudge(st, 0, _nudgeStep),
                icon: const Icon(Icons.keyboard_arrow_down),
              ),
            ],
          ),
        ),
        const SizedBox(height: 8),
        if (s != null)
          Wrap(
            spacing: 6,
            runSpacing: 6,
            children: [
              FilledButton.tonalIcon(
                onPressed: st.fitSelectedToFullscreen,
                icon: const Icon(Icons.fullscreen, size: 15),
                label: const Text('Tela Cheia (F)'),
              ),
              OutlinedButton(
                onPressed: () => st.scaleOrRotateSelectedSurface(scaleFactor: 1.05),
                child: const Text('Escala +'),
              ),
              OutlinedButton(
                onPressed: () => st.scaleOrRotateSelectedSurface(scaleFactor: 0.95),
                child: const Text('Escala -'),
              ),
              OutlinedButton(
                onPressed: () => st.scaleOrRotateSelectedSurface(angleDeg: -5),
                child: const Text('-5°'),
              ),
              OutlinedButton(
                onPressed: () => st.scaleOrRotateSelectedSurface(angleDeg: 5),
                child: const Text('+5°'),
              ),
              if (s.type == SurfaceType.gridWarp) ...[
                OutlinedButton(
                  onPressed: () => st.adjustSelectedGridSize(deltaCols: -1),
                  child: Text('Col - (${s.gridCols})'),
                ),
                OutlinedButton(
                  onPressed: () => st.adjustSelectedGridSize(deltaCols: 1),
                  child: Text('Col + (${s.gridCols})'),
                ),
                OutlinedButton(
                  onPressed: () => st.adjustSelectedGridSize(deltaRows: -1),
                  child: Text('Lin - (${s.gridRows})'),
                ),
                OutlinedButton(
                  onPressed: () => st.adjustSelectedGridSize(deltaRows: 1),
                  child: Text('Lin + (${s.gridRows})'),
                ),
              ],
            ],
          ),
      ],
    );
  }

  void _applyNudge(PiMapperState st, double dx, double dy) {
    st.beginVertexDrag();
    switch (_nudgeTarget) {
      case _NudgeTarget.surface:
        st.translateSelectedSurface(dx, dy);
      case _NudgeTarget.all:
        st.translateAllSurfaces(dx, dy);
      case _NudgeTarget.vertex:
        final s = st.selectedSurface;
        final idx = st.selectedVertexIndex ?? 0;
        if (s != null && idx < s.vertices.length) {
          final v = s.vertices[idx];
          st.updateVertexLive(s.id, idx, Vec2D(v.x + dx, v.y + dy));
        }
    }
  }

  Widget _buildMediaCropTab(PiMapperState st, MappedSurface s) {
    final videoNames = ['', ...st.remoteVideos.map((v) => v.name)];
    final currentVideo = videoNames.contains(s.sourcePath) ? s.sourcePath : '';
    final uMin = s.texCoords.isNotEmpty ? s.texCoords[0].x.clamp(0.0, 0.9) : 0.0;
    final vMin = s.texCoords.isNotEmpty ? s.texCoords[0].y.clamp(0.0, 0.9) : 0.0;
    final uMax = s.texCoords.length >= 3 ? s.texCoords[2].x.clamp(0.1, 1.0) : 1.0;
    final vMax = s.texCoords.length >= 3 ? s.texCoords[2].y.clamp(0.1, 1.0) : 1.0;

    return ListView(
      padding: const EdgeInsets.all(10),
      children: [
        Row(
          children: [
            Expanded(
              child: DropdownButtonFormField<String>(
                initialValue: currentVideo,
                isExpanded: true,
                decoration: const InputDecoration(
                  labelText: 'Vídeo atribuído à camada',
                  border: OutlineInputBorder(),
                  isDense: true,
                ),
                items: videoNames
                    .map((v) => DropdownMenuItem(
                          value: v,
                          child: Text(v.isEmpty ? '(Nenhum / Grade)' : v,
                              overflow: TextOverflow.ellipsis),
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
            ),
            IconButton(
              tooltip: 'Próxima fonte (TAB)',
              onPressed: st.remoteVideos.isNotEmpty ? st.selectNextSourceForSelected : null,
              icon: const Icon(Icons.skip_next),
            ),
          ],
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
          title: const Text('Perspectiva / Homografia (p)', style: TextStyle(fontSize: 12)),
          value: s.perspectiveWarp,
          onChanged: (v) => st.updateSelectedSurfaceProps(perspectiveWarp: v),
        ),
        if (s.texCoords.length == 4) ...[
          const Divider(),
          const Text('Recorte (Crop) rápido do vídeo:',
              style: TextStyle(fontSize: 12, fontWeight: FontWeight.w600)),
          RangeSlider(
            values: RangeValues(uMin, uMax > uMin ? uMax : (uMin + 0.05).clamp(0.0, 1.0)),
            onChanged: (r) => st.updateSelectedCropUv(
              uMin: r.start,
              vMin: vMin,
              uMax: r.end,
              vMax: vMax,
            ),
          ),
          RangeSlider(
            values: RangeValues(vMin, vMax > vMin ? vMax : (vMin + 0.05).clamp(0.0, 1.0)),
            onChanged: (r) => st.updateSelectedCropUv(
              uMin: uMin,
              vMin: r.start,
              uMax: uMax,
              vMax: r.end,
            ),
          ),
        ],
      ],
    );
  }

  Vec2D _screenToCanvas(Offset pos, Size size) {
    final sx = widget.state.project.canvasWidth / size.width;
    final sy = widget.state.project.canvasHeight / size.height;
    return Vec2D(pos.dx * sx, pos.dy * sy);
  }

  Vec2D _screenToUv(Offset pos, Size size) {
    return Vec2D((pos.dx / size.width).clamp(0.0, 1.0), (pos.dy / size.height).clamp(0.0, 1.0));
  }

  bool _pointInBoundingBox(Vec2D pt, List<Vec2D> verts) {
    if (verts.isEmpty) return false;
    double minX = verts.first.x, maxX = verts.first.x;
    double minY = verts.first.y, maxY = verts.first.y;
    for (final v in verts) {
      if (v.x < minX) minX = v.x;
      if (v.x > maxX) maxX = v.x;
      if (v.y < minY) minY = v.y;
      if (v.y > maxY) maxY = v.y;
    }
    return pt.x >= minX && pt.x <= maxX && pt.y >= minY && pt.y <= maxY;
  }

  void _onPanStart(Offset localPos, Size size) {
    final selected = widget.state.selectedSurface;

    // Modo Textura (UV): arrasta os pontos UV da camada selecionada
    if (_canvasMode == _EditorCanvasMode.textureUv) {
      if (selected == null) return;
      final uvPt = _screenToUv(localPos, size);
      int? bestIdx;
      double bestDist = 0.08;
      for (int i = 0; i < selected.texCoords.length; i++) {
        final t = selected.texCoords[i];
        final dist = (Offset(t.x, t.y) - Offset(uvPt.x, uvPt.y)).distance;
        if (dist < bestDist) {
          bestDist = dist;
          bestIdx = i;
        }
      }
      if (bestIdx != null) {
        widget.state.beginVertexDrag();
        widget.state.selectVertex(bestIdx);
        setState(() {
          _draggingVertexIndex = bestIdx;
          _draggingWholeSurface = false;
          _loupePos = selected.texCoords[bestIdx!];
        });
      }
      return;
    }

    // Modo Projeção
    final canvasPt = _screenToCanvas(localPos, size);
    if (selected != null) {
      int? bestIdx;
      double bestDist = 48.0;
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
        widget.state.selectVertex(bestIdx);
        setState(() {
          _draggingVertexIndex = bestIdx;
          _draggingWholeSurface = false;
          _loupePos = selected.vertices[bestIdx!];
        });
        return;
      }
    }

    for (final s in widget.state.project.surfaces.reversed) {
      if (!s.visible) continue;
      if (_pointInBoundingBox(canvasPt, s.vertices)) {
        widget.state.selectSurface(s.id);
        widget.state.beginVertexDrag();
        setState(() {
          _draggingVertexIndex = null;
          _draggingWholeSurface = true;
          _lastDragCanvasPos = canvasPt;
          _loupePos = canvasPt;
        });
        return;
      }
    }
  }

  void _onPanUpdate(Offset localPos, Size size) {
    final selected = widget.state.selectedSurface;
    if (selected == null) return;

    if (_canvasMode == _EditorCanvasMode.textureUv) {
      if (_draggingVertexIndex != null) {
        final uv = _screenToUv(localPos, size);
        widget.state.updateTexCoordLive(selected.id, _draggingVertexIndex!, uv);
        setState(() => _loupePos = uv);
      }
      return;
    }

    final pt = _screenToCanvas(localPos, size);
    if (_draggingVertexIndex != null) {
      widget.state.updateVertexLive(selected.id, _draggingVertexIndex!, pt);
      setState(() => _loupePos = pt);
    } else if (_draggingWholeSurface && _lastDragCanvasPos != null) {
      final dx = pt.x - _lastDragCanvasPos!.x;
      final dy = pt.y - _lastDragCanvasPos!.y;
      widget.state.translateSelectedSurface(dx, dy);
      setState(() {
        _lastDragCanvasPos = pt;
        _loupePos = pt;
      });
    }
  }

  void _onPanEnd() {
    setState(() {
      _draggingVertexIndex = null;
      _draggingWholeSurface = false;
      _lastDragCanvasPos = null;
      _loupePos = null;
    });
  }
}

class _MappingCanvasPainter extends CustomPainter {
  final MapperProject project;
  final String? selectedId;
  final int? selectedVertexIndex;
  final int? activeVertexIndex;
  final bool textureUvMode;

  _MappingCanvasPainter({
    required this.project,
    required this.selectedId,
    required this.selectedVertexIndex,
    required this.activeVertexIndex,
    required this.textureUvMode,
  });

  @override
  void paint(Canvas canvas, Size size) {
    canvas.drawRect(
      Offset.zero & size,
      Paint()..color = textureUvMode ? const Color(0xFF171226) : const Color(0xFF10141D),
    );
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

    if (textureUvMode) {
      final sel = project.surfaces.where((s) => s.id == selectedId).firstOrNull;
      if (sel == null || sel.texCoords.isEmpty) return;
      final pts = sel.texCoords.map((t) => Offset(t.x * size.width, t.y * size.height)).toList();
      final path = Path()..moveTo(pts.first.dx, pts.first.dy);
      for (int i = 1; i < pts.length; i++) {
        path.lineTo(pts[i].dx, pts[i].dy);
      }
      path.close();
      canvas.drawPath(path, Paint()..color = Colors.purpleAccent.withValues(alpha: 0.25));
      canvas.drawPath(
        path,
        Paint()
          ..color = Colors.purpleAccent
          ..strokeWidth = 2
          ..style = PaintingStyle.stroke,
      );
      for (int i = 0; i < pts.length; i++) {
        final active = i == activeVertexIndex || i == selectedVertexIndex;
        canvas.drawCircle(pts[i], active ? 9 : 6, Paint()..color = active ? Colors.amber : Colors.purpleAccent);
      }
      return;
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
          ..color = (isSel ? Colors.cyanAccent : Colors.blueGrey).withValues(alpha: 0.24 * s.opacity)
          ..style = PaintingStyle.fill,
      );
      canvas.drawPath(
        path,
        Paint()
          ..color = isSel ? Colors.cyanAccent : Colors.white54
          ..strokeWidth = isSel ? 2.2 : 1.2
          ..style = PaintingStyle.stroke,
      );

      double cx = 0, cy = 0;
      for (final p in pts) {
        cx += p.dx;
        cy += p.dy;
      }
      cx /= pts.length;
      cy /= pts.length;
      final tp = TextPainter(
        text: TextSpan(
          text: 'L${s.layer + 1} • ${s.name}',
          style: TextStyle(
            color: isSel ? Colors.cyanAccent : Colors.white70,
            fontSize: 11,
            fontWeight: FontWeight.w600,
          ),
        ),
        textDirection: TextDirection.ltr,
      )..layout();
      tp.paint(canvas, Offset(cx - tp.width / 2, cy - tp.height / 2));

      if (isSel) {
        for (int i = 0; i < pts.length; i++) {
          final active = i == activeVertexIndex || i == selectedVertexIndex;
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
