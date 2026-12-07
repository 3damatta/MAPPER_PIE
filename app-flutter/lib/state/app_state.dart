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
    notifyListeners();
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
