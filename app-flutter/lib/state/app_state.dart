import 'dart:async';
import 'dart:convert';
import 'dart:io';
import 'dart:math' as math;

import 'package:flutter/foundation.dart';

import '../models/protocol_models.dart';
import '../services/pi_api_client.dart';
import '../services/pi_ws_client.dart';
import '../services/wifi_hotspot_service.dart';

/// Estado global reativo do aplicativo PiMapper.
class PiMapperState extends ChangeNotifier {
  final WifiHotspotService wifiService = WifiHotspotService();

  PairingConfig pairing = const PairingConfig();
  WsConnectionStatus wsStatus = WsConnectionStatus.disconnected;
  int? latencyMs;
  PiStatus piStatus = const PiStatus();
  TestPatternMode testPattern = TestPatternMode.off;

  MapperProject project = MapperProject(
    name: 'default',
    canvasWidth: 1280,
    canvasHeight: 720,
    surfaces: [
      MappedSurface.createDefault(id: 'quad_1', type: SurfaceType.quad),
    ],
  );

  String? selectedSurfaceId = 'quad_1';
  int? selectedVertexIndex;
  bool snapEnabled = true;
  bool isPlaying = true;
  String? lastError;

  List<RemoteMediaItem> remoteVideos = [];
  List<RemoteMediaItem> remoteProjects = [];
  UploadProgress? activeUpload;
  UploadCancelToken? _uploadCancelToken;
  int _lastUploadOffset = 0;

  // Pilha de Desfazer / Refazer (até 50 estados)
  final List<MapperProject> _undoStack = [];
  final List<MapperProject> _redoStack = [];

  PiApiClient? _api;
  PiWsClient? _ws;
  Timer? _statusPollTimer;

  bool get canUndo => _undoStack.isNotEmpty;
  bool get canRedo => _redoStack.isNotEmpty;

  MappedSurface? get selectedSurface {
    if (selectedSurfaceId == null) return null;
    for (final s in project.surfaces) {
      if (s.id == selectedSurfaceId) return s;
    }
    return null;
  }

  void _pushUndo() {
    if (_undoStack.length >= 50) _undoStack.removeAt(0);
    _undoStack.add(project);
    _redoStack.clear();
  }

  void undo() {
    if (_undoStack.isEmpty) return;
    _redoStack.add(project);
    project = _undoStack.removeLast();
    _syncEntireProjectToPi();
    notifyListeners();
  }

  void redo() {
    if (_redoStack.isEmpty) return;
    _undoStack.add(project);
    project = _redoStack.removeLast();
    _syncEntireProjectToPi();
    notifyListeners();
  }

  void toggleSnap() {
    snapEnabled = !snapEnabled;
    notifyListeners();
  }

  void selectSurface(String? id) {
    selectedSurfaceId = id;
    selectedVertexIndex = null;
    notifyListeners();
  }

  void selectVertex(int? index) {
    selectedVertexIndex = index;
    notifyListeners();
  }

  void cycleVertex(int delta) {
    final s = selectedSurface;
    if (s == null || s.vertices.isEmpty) return;
    final cur = selectedVertexIndex ?? 0;
    selectedVertexIndex = (cur + delta) % s.vertices.length;
    if (selectedVertexIndex! < 0) selectedVertexIndex = selectedVertexIndex! + s.vertices.length;
    notifyListeners();
  }

  void clearComposition() {
    if (project.surfaces.isEmpty) return;
    _pushUndo();
    for (final s in project.surfaces) {
      _ws?.sendCommand('surface_remove', {'id': s.id});
    }
    project = project.copyWith(surfaces: []);
    selectedSurfaceId = null;
    selectedVertexIndex = null;
    notifyListeners();
  }

  void adjustSelectedGridSize({int deltaCols = 0, int deltaRows = 0}) {
    final s = selectedSurface;
    if (s == null || s.type != SurfaceType.gridWarp) return;
    final newCols = (s.gridCols + deltaCols).clamp(1, 12);
    final newRows = (s.gridRows + deltaRows).clamp(1, 12);
    if (newCols == s.gridCols && newRows == s.gridRows) return;
    _pushUndo();
    final rebuilt = MappedSurface.createDefault(
      id: s.id,
      type: SurfaceType.gridWarp,
      canvasWidth: project.canvasWidth.toDouble(),
      canvasHeight: project.canvasHeight.toDouble(),
      layer: s.layer,
      gridCols: newCols,
      gridRows: newRows,
    ).copyWith(
      name: s.name,
      visible: s.visible,
      opacity: s.opacity,
      brightness: s.brightness,
      sourceType: s.sourceType,
      sourcePath: s.sourcePath,
      loop: s.loop,
      volume: s.volume,
    );
    project = project.copyWith(
      surfaces: project.surfaces.map((e) => e.id == s.id ? rebuilt : e).toList(),
    );
    selectedVertexIndex = null;
    _ws?.sendCommand('surface_remove', {'id': s.id});
    _ws?.sendCommand('surface_add', {
      'id': s.id,
      'surfaceType': 'grid_warp',
      'gridCols': newCols,
      'gridRows': newRows,
    });
    notifyListeners();
  }

  void updateTexCoordLive(String surfaceId, int index, Vec2D uv) {
    final u = uv.x.clamp(0.0, 1.0);
    final v = uv.y.clamp(0.0, 1.0);
    final updated = project.surfaces.map((s) {
      if (s.id != surfaceId || index < 0 || index >= s.texCoords.length) return s;
      final uvs = List<Vec2D>.from(s.texCoords);
      uvs[index] = Vec2D(u, v);
      return s.copyWith(texCoords: uvs);
    }).toList();
    project = project.copyWith(surfaces: updated);
    _ws?.sendVertexDeltaThrottled(surfaceId: surfaceId, index: index, u: u, v: v);
    notifyListeners();
  }

  void translateAllSurfaces(double dx, double dy) {
    final w = project.canvasWidth.toDouble();
    final h = project.canvasHeight.toDouble();
    final updated = project.surfaces.map((s) {
      final verts = s.vertices
          .map((v) => Vec2D((v.x + dx).clamp(0.0, w), (v.y + dy).clamp(0.0, h)))
          .toList();
      for (int i = 0; i < verts.length; i++) {
        _ws?.sendCommand('surface_vertices_delta', {
          'id': s.id,
          'index': i,
          'x': verts[i].x,
          'y': verts[i].y,
        });
      }
      return s.copyWith(vertices: verts);
    }).toList();
    project = project.copyWith(surfaces: updated);
    notifyListeners();
  }

  void selectNextSourceForSelected() {
    final s = selectedSurface;
    if (s == null || remoteVideos.isEmpty) return;
    final names = remoteVideos.map((v) => v.name).toList();
    final idx = names.indexOf(s.sourcePath);
    final nextName = names[(idx + 1) % names.length];
    updateSelectedSurfaceProps(sourceType: SourceType.video, sourcePath: nextName);
  }

  /// Aplica URI de QR Code (`pimapper://connect?...`) e conecta.
  Future<bool> applyQrAndConnect(String rawUri) async {
    final parsed = PairingConfig.tryParseQrUri(rawUri);
    if (parsed == null) {
      lastError = 'QR Code inválido. Esperado: pimapper://connect?ssid=...&token=...';
      notifyListeners();
      return false;
    }
    pairing = parsed;
    lastError = null;
    notifyListeners();
    return connect();
  }

  void updatePairing(PairingConfig newConfig) {
    pairing = newConfig;
    notifyListeners();
  }

  Future<bool> connect({bool bindWifi = true}) async {
    lastError = null;
    notifyListeners();

    if (bindWifi && pairing.ssid.isNotEmpty && pairing.password.isNotEmpty) {
      await wifiService.connectAndBindHotspot(
        ssid: pairing.ssid,
        password: pairing.password,
      );
    }

    _api?.dispose();
    _api = PiApiClient(pairing);

    await _ws?.disconnect();
    _ws = PiWsClient(
      pairing,
      onStatusChanged: (st) {
        wsStatus = st;
        notifyListeners();
      },
      onLatencyUpdated: (ms) {
        latencyMs = ms;
        notifyListeners();
      },
      onMessage: _handleWsMessage,
      onReconnected: () {
        // Reconciliação automática de estado após reconexão
        _ws?.sendCommand('get_state', const {});
        refreshStatusAndLists();
      },
    );

    await _ws!.connect();
    _startStatusPolling();
    return wsStatus == WsConnectionStatus.connected;
  }

  Future<void> discoverAndFillHost() async {
    final host = await wifiService.discoverPiHost();
    pairing = PairingConfig(
      ssid: pairing.ssid,
      password: pairing.password,
      host: host,
      port: pairing.port,
      token: pairing.token,
    );
    notifyListeners();
  }

  Future<void> disconnect() async {
    _statusPollTimer?.cancel();
    await _ws?.disconnect();
    await wifiService.unbind();
    wsStatus = WsConnectionStatus.disconnected;
    notifyListeners();
  }

  void _startStatusPolling() {
    _statusPollTimer?.cancel();
    _statusPollTimer = Timer.periodic(const Duration(seconds: 5), (_) {
      if (wsStatus == WsConnectionStatus.connected) {
        refreshStatus();
      }
    });
  }

  Future<void> refreshStatusAndLists() async {
    await Future.wait([refreshStatus(), refreshVideos(), refreshProjects()]);
  }

  Future<void> refreshStatus() async {
    if (_api == null) return;
    try {
      piStatus = await _api!.getStatus();
      lastError = null;
      notifyListeners();
    } catch (e) {
      lastError = e.toString();
      notifyListeners();
    }
  }

  Future<void> refreshVideos() async {
    if (_api == null) return;
    try {
      remoteVideos = await _api!.listVideos();
      notifyListeners();
    } catch (_) {}
  }

  Future<void> refreshProjects() async {
    if (_api == null) return;
    try {
      remoteProjects = await _api!.listProjects();
      notifyListeners();
    } catch (_) {}
  }

  void _handleWsMessage(Map<String, dynamic> msg) {
    if (msg['ok'] == false) {
      final err = msg['error'];
      if (err is Map) {
        lastError = '${err['code']}: ${err['message']}';
        notifyListeners();
      }
      return;
    }

    if (msg['type'] == 'state' && msg['data'] is Map) {
      project = MapperProject.fromJson(Map<String, dynamic>.from(msg['data'] as Map));
      if (project.surfaces.isNotEmpty &&
          !project.surfaces.any((s) => s.id == selectedSurfaceId)) {
        selectedSurfaceId = project.surfaces.first.id;
      }
      notifyListeners();
    }
  }

  // ============================================================================
  // Edição de Superfícies (tempo real + Undo/Redo)
  // ============================================================================

  void addSurface(SurfaceType type, {int gridCols = 2, int gridRows = 2}) {
    _pushUndo();
    final id = '${surfaceTypeToWire(type)}_${DateTime.now().millisecondsSinceEpoch % 10000}';
    final s = MappedSurface.createDefault(
      id: id,
      type: type,
      canvasWidth: project.canvasWidth.toDouble(),
      canvasHeight: project.canvasHeight.toDouble(),
      layer: project.surfaces.length,
      gridCols: gridCols,
      gridRows: gridRows,
    );
    project = project.copyWith(surfaces: [...project.surfaces, s]);
    selectedSurfaceId = id;

    _ws?.sendCommand('surface_add', {
      'id': id,
      'surfaceType': surfaceTypeToWire(type),
      'gridCols': gridCols,
      'gridRows': gridRows,
    });
    notifyListeners();
  }

  void removeSelectedSurface() {
    final s = selectedSurface;
    if (s == null) return;
    _pushUndo();
    final next = project.surfaces.where((e) => e.id != s.id).toList();
    project = project.copyWith(surfaces: next);
    selectedSurfaceId = next.isNotEmpty ? next.first.id : null;
    _ws?.sendCommand('surface_remove', {'id': s.id});
    notifyListeners();
  }

  void duplicateSelectedSurface() {
    final s = selectedSurface;
    if (s == null) return;
    _pushUndo();
    final newId = '${surfaceTypeToWire(s.type)}_${DateTime.now().millisecondsSinceEpoch % 10000}';
    final offsetVerts = s.vertices
        .map((v) => Vec2D(
              (v.x + 30).clamp(0.0, project.canvasWidth.toDouble()),
              (v.y + 30).clamp(0.0, project.canvasHeight.toDouble()),
            ))
        .toList();
    final copy = MappedSurface(
      id: newId,
      name: '${s.name} (cópia)',
      type: s.type,
      layer: project.surfaces.length,
      visible: s.visible,
      opacity: s.opacity,
      brightness: s.brightness,
      perspectiveWarp: s.perspectiveWarp,
      gridCols: s.gridCols,
      gridRows: s.gridRows,
      sourceType: s.sourceType,
      sourcePath: s.sourcePath,
      loop: s.loop,
      volume: s.volume,
      vertices: offsetVerts,
      texCoords: List<Vec2D>.from(s.texCoords),
    );
    project = project.copyWith(surfaces: [...project.surfaces, copy]);
    selectedSurfaceId = newId;
    _ws?.sendCommand('surface_add', {
      'id': newId,
      'surfaceType': surfaceTypeToWire(copy.type),
      'gridCols': copy.gridCols,
      'gridRows': copy.gridRows,
    });
    _replaceSurfaceVertices(newId, offsetVerts);
  }

  void reorderLayer(String surfaceId, int delta) {
    final idx = project.surfaces.indexWhere((s) => s.id == surfaceId);
    if (idx < 0) return;
    final target = (idx + delta).clamp(0, project.surfaces.length - 1);
    if (target == idx) return;
    _pushUndo();
    final list = List<MappedSurface>.from(project.surfaces);
    final item = list.removeAt(idx);
    list.insert(target, item);
    final reindexed = <MappedSurface>[];
    for (int i = 0; i < list.length; i++) {
      final updated = list[i].copyWith(layer: i);
      reindexed.add(updated);
      _ws?.sendCommand('surface_update', {'id': updated.id, 'layer': i});
    }
    project = project.copyWith(surfaces: reindexed);
    notifyListeners();
  }

  void toggleSurfaceVisibility(String surfaceId) {
    final s = project.surfaces.where((e) => e.id == surfaceId).firstOrNull;
    if (s == null) return;
    _pushUndo();
    final nextVis = !s.visible;
    final updated = project.surfaces
        .map((e) => e.id == surfaceId ? e.copyWith(visible: nextVis) : e)
        .toList();
    project = project.copyWith(surfaces: updated);
    _ws?.sendCommand('surface_update', {'id': surfaceId, 'visible': nextVis});
    notifyListeners();
  }

  void fitSelectedToFullscreen() {
    final s = selectedSurface;
    if (s == null) return;
    _pushUndo();
    final w = project.canvasWidth.toDouble();
    final h = project.canvasHeight.toDouble();
    if (s.type == SurfaceType.quad || s.type == SurfaceType.circle) {
      _replaceSurfaceVertices(s.id, [Vec2D(0, 0), Vec2D(w, 0), Vec2D(w, h), Vec2D(0, h)]);
    } else {
      final fresh = MappedSurface.createDefault(
        id: s.id,
        type: s.type,
        canvasWidth: w * 2,
        canvasHeight: h * 2,
        gridCols: s.gridCols,
        gridRows: s.gridRows,
      );
      final clamped = fresh.vertices
          .map((v) => Vec2D((v.x - w * 0.5).clamp(0.0, w), (v.y - h * 0.5).clamp(0.0, h)))
          .toList();
      _replaceSurfaceVertices(s.id, clamped);
    }
  }

  void centerSelectedSurface() {
    final s = selectedSurface;
    if (s == null || s.vertices.isEmpty) return;
    _pushUndo();
    double cx = 0, cy = 0;
    for (final v in s.vertices) {
      cx += v.x;
      cy += v.y;
    }
    cx /= s.vertices.length;
    cy /= s.vertices.length;
    final dx = project.canvasWidth * 0.5 - cx;
    final dy = project.canvasHeight * 0.5 - cy;
    translateSelectedSurface(dx, dy);
  }

  void beginVertexDrag() => _pushUndo();

  void updateVertexLive(String surfaceId, int index, Vec2D newPos) {
    var x = newPos.x.clamp(0.0, project.canvasWidth.toDouble());
    var y = newPos.y.clamp(0.0, project.canvasHeight.toDouble());

    if (snapEnabled) {
      const grid = 10.0;
      x = (x / grid).round() * grid;
      y = (y / grid).round() * grid;
    }

    final updated = project.surfaces.map((s) {
      if (s.id != surfaceId || index < 0 || index >= s.vertices.length) return s;
      final verts = List<Vec2D>.from(s.vertices);
      verts[index] = Vec2D(x, y);
      return s.copyWith(vertices: verts);
    }).toList();

    project = project.copyWith(surfaces: updated);
    _ws?.sendVertexDeltaThrottled(surfaceId: surfaceId, index: index, x: x, y: y);
    notifyListeners();
  }

  void translateSelectedSurface(double dx, double dy) {
    final s = selectedSurface;
    if (s == null) return;
    final verts = s.vertices
        .map((v) => Vec2D(
              (v.x + dx).clamp(0.0, project.canvasWidth.toDouble()),
              (v.y + dy).clamp(0.0, project.canvasHeight.toDouble()),
            ))
        .toList();
    _replaceSurfaceVertices(s.id, verts);
  }

  void scaleOrRotateSelectedSurface({double scaleFactor = 1.0, double angleDeg = 0.0}) {
    final s = selectedSurface;
    if (s == null || s.vertices.isEmpty) return;
    _pushUndo();

    double cx = 0, cy = 0;
    for (final v in s.vertices) {
      cx += v.x;
      cy += v.y;
    }
    cx /= s.vertices.length;
    cy /= s.vertices.length;

    final rad = angleDeg * math.pi / 180.0;
    final cosA = math.cos(rad);
    final sinA = math.sin(rad);

    final verts = s.vertices.map((v) {
      final rx = (v.x - cx) * scaleFactor;
      final ry = (v.y - cy) * scaleFactor;
      final nx = cx + rx * cosA - ry * sinA;
      final ny = cy + rx * sinA + ry * cosA;
      return Vec2D(
        nx.clamp(0.0, project.canvasWidth.toDouble()),
        ny.clamp(0.0, project.canvasHeight.toDouble()),
      );
    }).toList();

    _replaceSurfaceVertices(s.id, verts);
  }

  void _replaceSurfaceVertices(String surfaceId, List<Vec2D> verts) {
    final updated = project.surfaces
        .map((s) => s.id == surfaceId ? s.copyWith(vertices: verts) : s)
        .toList();
    project = project.copyWith(surfaces: updated);
    for (int i = 0; i < verts.length; i++) {
      _ws?.sendCommand('surface_vertices_delta', {
        'id': surfaceId,
        'index': i,
        'x': verts[i].x,
        'y': verts[i].y,
      });
    }
    notifyListeners();
  }

  void updateSelectedSurfaceProps({
    String? sourcePath,
    SourceType? sourceType,
    double? opacity,
    double? brightness,
    bool? loop,
    double? volume,
    bool? visible,
    bool? perspectiveWarp,
    int? layer,
  }) {
    final s = selectedSurface;
    if (s == null) return;
    _pushUndo();

    final next = s.copyWith(
      sourcePath: sourcePath,
      sourceType: sourceType,
      opacity: opacity,
      brightness: brightness,
      loop: loop,
      volume: volume,
      visible: visible,
      perspectiveWarp: perspectiveWarp,
      layer: layer,
    );

    final list = project.surfaces.map((e) => e.id == s.id ? next : e).toList()
      ..sort((a, b) => a.layer.compareTo(b.layer));
    project = project.copyWith(surfaces: list);

    _ws?.sendCommand('surface_update', {
      'id': next.id,
      'sourceType': sourceTypeToWire(next.sourceType),
      'sourcePath': next.sourcePath,
      'opacity': next.opacity,
      'brightness': next.brightness,
      'loop': next.loop,
      'volume': next.volume,
      'visible': next.visible,
      'perspectiveWarp': next.perspectiveWarp,
      'layer': next.layer,
    });
    notifyListeners();
  }

  void updateSelectedCropUv({
    required double uMin,
    required double vMin,
    required double uMax,
    required double vMax,
  }) {
    final s = selectedSurface;
    if (s == null || s.texCoords.length < 4) return;
    _pushUndo();
    final newUvs = [
      Vec2D(uMin, vMin),
      Vec2D(uMax, vMin),
      Vec2D(uMax, vMax),
      Vec2D(uMin, vMax),
    ];
    final updated = project.surfaces
        .map((e) => e.id == s.id ? e.copyWith(texCoords: newUvs) : e)
        .toList();
    project = project.copyWith(surfaces: updated);
    for (int i = 0; i < 4; i++) {
      _ws?.sendCommand('surface_vertices_delta', {
        'id': s.id,
        'index': i,
        'u': newUvs[i].x,
        'v': newUvs[i].y,
      });
    }
    notifyListeners();
  }

  // ============================================================================
  // Reprodução, Modo de Teste, Upload, Projetos e Sistema
  // ============================================================================

  void sendPlayback(String action) {
    if (action == 'play') isPlaying = true;
    if (action == 'pause' || action == 'stop') isPlaying = false;
    _ws?.sendCommand('playback', {'action': action});
    notifyListeners();
  }

  void setTestPattern(TestPatternMode mode) {
    testPattern = mode;
    final wire = switch (mode) {
      TestPatternMode.off => 'off',
      TestPatternMode.grid => 'grid',
      TestPatternMode.colorBars => 'bars',
    };
    _ws?.sendCommand('test_pattern', {'mode': wire});
    notifyListeners();
  }

  Future<void> uploadVideoFile(File file, String remoteName, {bool resume = false}) async {
    if (_api == null) {
      lastError = 'Conecte-se ao Raspberry Pi antes de enviar vídeos.';
      notifyListeners();
      return;
    }
    _uploadCancelToken = UploadCancelToken();
    try {
      _lastUploadOffset = await _api!.uploadVideoResumable(
        file: file,
        remoteName: remoteName,
        resumeOffset: resume ? _lastUploadOffset : 0,
        cancelToken: _uploadCancelToken,
        onProgress: (p) {
          activeUpload = p;
          notifyListeners();
        },
      );
      if (activeUpload?.completed == true) {
        _lastUploadOffset = 0;
        await refreshVideos();
      }
    } catch (e) {
      lastError = 'Erro no upload: $e';
      notifyListeners();
    }
  }

  void cancelUpload() {
    _uploadCancelToken?.cancel();
  }

  Future<void> deleteRemoteVideo(String name) async {
    if (_api == null) return;
    await _api!.deleteVideo(name);
    await refreshVideos();
  }

  void saveProjectOnPi(String name) {
    project = project.copyWith(name: name);
    _ws?.sendCommand('project_save', {'name': name});
    refreshProjects();
    notifyListeners();
  }

  void loadProjectFromPi(String name) {
    _ws?.sendCommand('project_load', {'name': name});
  }

  bool importProjectJson(String rawJson) {
    try {
      final parsed = MapperProject.fromJson(jsonDecode(rawJson) as Map<String, dynamic>);
      _pushUndo();
      project = parsed;
      selectedSurfaceId = parsed.surfaces.isNotEmpty ? parsed.surfaces.first.id : null;
      _syncEntireProjectToPi();
      notifyListeners();
      return true;
    } catch (e) {
      lastError = 'JSON de projeto inválido: $e';
      notifyListeners();
      return false;
    }
  }

  Future<void> sendSystemAction(String action) async {
    if (_api == null) return;
    try {
      await _api!.postSystemAction(action);
      lastError = null;
    } catch (e) {
      lastError = e.toString();
    }
    notifyListeners();
  }

  void _syncEntireProjectToPi() {
    for (final s in project.surfaces) {
      for (int i = 0; i < s.vertices.length; i++) {
        _ws?.sendCommand('surface_vertices_delta', {
          'id': s.id,
          'index': i,
          'x': s.vertices[i].x,
          'y': s.vertices[i].y,
        });
      }
    }
  }

  @override
  void dispose() {
    _statusPollTimer?.cancel();
    _ws?.disconnect();
    _api?.dispose();
    super.dispose();
  }
}
