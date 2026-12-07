import 'dart:convert';
import 'dart:io';

import 'package:crypto/crypto.dart';
import 'package:pimapper_app/models/protocol_models.dart';

/// Servidor Mock ("Pi simulado") que implementa o protocolo REST + Upload Resumível + WebSocket v1
/// para testes de integração do aplicativo Flutter sem precisar de um Raspberry Pi físico.
class MockPiServer {
  final String token;
  HttpServer? _server;
  late Directory _mediaDir;
  MapperProject project = MapperProject(
    name: 'mock_project',
    canvasWidth: 1280,
    canvasHeight: 720,
    surfaces: [MappedSurface.createDefault(id: 'quad_1', type: SurfaceType.quad)],
  );

  int uploadChunksReceived = 0;
  int wsMessagesReceived = 0;

  MockPiServer({this.token = 'mock_token_123456'});

  int get port => _server!.port;
  String get host => '127.0.0.1';

  Future<void> start() async {
    _mediaDir = await Directory.systemTemp.createTemp('pimapper_mock_');
    _server = await HttpServer.bind(InternetAddress.loopbackIPv4, 0);
    _server!.listen(_handleRequest);
  }

  Future<void> stop() async {
    await _server?.close(force: true);
    if (await _mediaDir.exists()) {
      await _mediaDir.delete(recursive: true);
    }
  }

  bool _isAuthorized(HttpRequest req) {
    final auth = req.headers.value('authorization') ?? '';
    if (auth == 'Bearer $token') return true;
    return req.uri.queryParameters['token'] == token;
  }

  Future<void> _handleRequest(HttpRequest req) async {
    final path = req.uri.path;

    if (path == '/ws' && WebSocketTransformer.isUpgradeRequest(req)) {
      if (!_isAuthorized(req)) {
        req.response
          ..statusCode = HttpStatus.unauthorized
          ..write('{"error":"UNAUTHORIZED"}');
        await req.response.close();
        return;
      }
      final ws = await WebSocketTransformer.upgrade(req);
      ws.listen((data) {
        if (data is! String) return;
        wsMessagesReceived++;
        final msg = jsonDecode(data) as Map<String, dynamic>;
        final id = (msg['id'] ?? '') as String;
        final type = (msg['type'] ?? '') as String;
        final payload = Map<String, dynamic>.from((msg['payload'] as Map?) ?? const {});

        if (type == 'ping') {
          ws.add(jsonEncode({'v': 1, 'id': id, 'ok': true, 'type': 'pong', 'data': {}}));
        } else if (type == 'get_state') {
          ws.add(jsonEncode({'v': 1, 'id': id, 'ok': true, 'type': 'state', 'data': project.toJson()}));
        } else if (type == 'surface_vertices_delta') {
          final sid = payload['id'] as String;
          final idx = (payload['index'] as num).toInt();
          final x = (payload['x'] as num).toDouble();
          final y = (payload['y'] as num).toDouble();
          project = project.copyWith(
            surfaces: project.surfaces.map((s) {
              if (s.id != sid) return s;
              final verts = List<Vec2D>.from(s.vertices);
              verts[idx] = Vec2D(x, y);
              return s.copyWith(vertices: verts);
            }).toList(),
          );
          ws.add(jsonEncode({'v': 1, 'id': id, 'ok': true, 'type': type, 'data': {'id': sid}}));
        } else {
          ws.add(jsonEncode({'v': 1, 'id': id, 'ok': true, 'type': type, 'data': {}}));
        }
      });
      return;
    }

    if (path == '/api/health') {
      req.response
        ..statusCode = HttpStatus.ok
        ..headers.contentType = ContentType.json
        ..write('{"ok":true,"v":1}');
      await req.response.close();
      return;
    }

    if (!_isAuthorized(req)) {
      req.response
        ..statusCode = HttpStatus.unauthorized
        ..write('{"ok":false,"error":"UNAUTHORIZED"}');
      await req.response.close();
      return;
    }

    if (req.method == 'GET' && path == '/api/status') {
      req.response
        ..statusCode = HttpStatus.ok
        ..headers.contentType = ContentType.json
        ..write(jsonEncode({
          'ok': true,
          'v': 1,
          'cpuPercent': 28.5,
          'tempCelsius': 54.2,
          'freeDiskBytes': 8 * 1024 * 1024 * 1024,
          'ramUsedMb': 112,
          'fps': 30.0,
          'activeVideo': 'demo_720p.mp4',
        }));
      await req.response.close();
      return;
    }

    if (req.method == 'GET' && path == '/api/videos') {
      final files = _mediaDir
          .listSync()
          .whereType<File>()
          .where((f) => !f.uri.pathSegments.last.startsWith('.'))
          .map((f) => {'name': f.uri.pathSegments.last, 'size': f.lengthSync(), 'mtime': 0})
          .toList();
      req.response
        ..statusCode = HttpStatus.ok
        ..headers.contentType = ContentType.json
        ..write(jsonEncode({'ok': true, 'items': files}));
      await req.response.close();
      return;
    }

    if (req.method == 'PUT' && path.startsWith('/api/videos/')) {
      final name = Uri.decodeComponent(path.substring('/api/videos/'.length));
      final rangeHdr = req.headers.value('content-range') ?? '';
      final match = RegExp(r'bytes (\d+)-(\d+)/(\d+)').firstMatch(rangeHdr);
      if (match == null) {
        req.response.statusCode = HttpStatus.badRequest;
        await req.response.close();
        return;
      }
      final start = int.parse(match.group(1)!);
      final total = int.parse(match.group(3)!);
      final bytes = await req.fold<List<int>>(<int>[], (a, b) => a..addAll(b));

      final partFile = File('${_mediaDir.path}/.$name.part');
      final raf = await partFile.open(mode: FileMode.writeOnlyAppend);
      await raf.setPosition(start);
      await raf.writeFrom(bytes);
      await raf.close();
      uploadChunksReceived++;

      if (start + bytes.length < total) {
        req.response
          ..statusCode = HttpStatus.partialContent
          ..headers.contentType = ContentType.json
          ..write(jsonEncode({'ok': true, 'complete': false, 'received': start + bytes.length}));
        await req.response.close();
        return;
      }

      final expectedSha = req.headers.value('x-content-sha256');
      final computedSha = (await sha256.bind(partFile.openRead()).first).toString();
      if (expectedSha != null && expectedSha != computedSha) {
        await partFile.delete();
        req.response
          ..statusCode = HttpStatus.unprocessableEntity
          ..write('{"ok":false,"error":"CHECKSUM_MISMATCH"}');
        await req.response.close();
        return;
      }

      final finalFile = File('${_mediaDir.path}/$name');
      await partFile.rename(finalFile.path);
      req.response
        ..statusCode = HttpStatus.created
        ..headers.contentType = ContentType.json
        ..write(jsonEncode({'ok': true, 'complete': true, 'file': name, 'sha256': computedSha}));
      await req.response.close();
      return;
    }

    req.response.statusCode = HttpStatus.notFound;
    await req.response.close();
  }
}
