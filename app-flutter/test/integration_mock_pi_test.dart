import 'dart:io';

import 'package:flutter_test/flutter_test.dart';
import 'package:pimapper_app/models/protocol_models.dart';
import 'package:pimapper_app/services/pi_api_client.dart';
import 'package:pimapper_app/services/pi_ws_client.dart';

import 'mock_pi_server.dart';

void main() {
  late MockPiServer mockPi;
  late PairingConfig cfg;

  setUp(() async {
    mockPi = MockPiServer(token: 'token_integracao_001');
    await mockPi.start();
    cfg = PairingConfig(host: mockPi.host, port: mockPi.port, token: mockPi.token);
  });

  tearDown(() async {
    await mockPi.stop();
  });

  test('REST: health, status e upload resumível com cancelamento, retomada e SHA-256', () async {
    final api = PiApiClient(cfg);
    addTearDown(api.dispose);

    expect(await api.checkHealth(), isTrue);

    final status = await api.getStatus();
    expect(status.fps, 30.0);
    expect(status.tempCelsius, closeTo(54.2, 0.1));

    // Cria arquivo de teste de 256 KB e envia em chunks de 64 KB
    final tmpDir = await Directory.systemTemp.createTemp('pimapper_up_');
    addTearDown(() => tmpDir.delete(recursive: true));
    final sample = File('${tmpDir.path}/clip_720p.mp4');
    await sample.writeAsBytes(List<int>.generate(256 * 1024, (i) => i % 251));

    // Simula cancelamento após o 1º chunk (64 KB)
    final cancel = UploadCancelToken();
    final partialOffset = await api.uploadVideoResumable(
      file: sample,
      remoteName: 'clip_720p.mp4',
      chunkSize: 64 * 1024,
      cancelToken: cancel,
      onProgress: (p) {
        if (p.sentBytes >= 64 * 1024) cancel.cancel();
      },
    );
    expect(partialOffset, 64 * 1024);

    // Retoma do offset 64 KB até concluir com validação SHA-256
    UploadProgress? finalProg;
    final totalSent = await api.uploadVideoResumable(
      file: sample,
      remoteName: 'clip_720p.mp4',
      chunkSize: 64 * 1024,
      resumeOffset: partialOffset,
      onProgress: (p) => finalProg = p,
    );
    expect(totalSent, 256 * 1024);
    expect(finalProg?.completed, isTrue);

    final videos = await api.listVideos();
    expect(videos.any((v) => v.name == 'clip_720p.mp4' && v.sizeBytes == 256 * 1024), isTrue);
  });

  test('WebSocket: conecta, envia delta de vértice em < 100 ms e reconcilia estado', () async {
    final received = <Map<String, dynamic>>[];
    final ws = PiWsClient(cfg, onMessage: received.add);
    addTearDown(ws.disconnect);

    await ws.connect();
    expect(ws.status, WsConnectionStatus.connected);

    final sw = Stopwatch()..start();
    ws.sendVertexDeltaThrottled(surfaceId: 'quad_1', index: 0, x: 111.5, y: 222.5);

    // Aguarda resposta do mock
    for (int i = 0; i < 40 && received.isEmpty; i++) {
      await Future<void>.delayed(const Duration(milliseconds: 5));
    }
    sw.stop();

    expect(received, isNotEmpty);
    expect(received.first['ok'], isTrue);
    expect(sw.elapsedMilliseconds, lessThan(100));
    expect(mockPi.project.surfaces.first.vertices.first.x, 111.5);
    expect(mockPi.project.surfaces.first.vertices.first.y, 222.5);
  });
}
