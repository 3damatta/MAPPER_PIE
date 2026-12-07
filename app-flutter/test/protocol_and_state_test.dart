import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';

import 'package:pimapper_app/main.dart';
import 'package:pimapper_app/models/protocol_models.dart';
import 'package:pimapper_app/state/app_state.dart';

void main() {
  group('Protocolo Dart e Modelos', () {
    test('Parseia QR Code pimapper://connect corretamente', () {
      const qr =
          'pimapper://connect?ssid=PiMapper-A1&pass=Secreta12345&host=192.168.4.1&port=8080&token=tok_xyz_999';
      final cfg = PairingConfig.tryParseQrUri(qr);
      expect(cfg, isNotNull);
      expect(cfg!.ssid, 'PiMapper-A1');
      expect(cfg.password, 'Secreta12345');
      expect(cfg.host, '192.168.4.1');
      expect(cfg.port, 8080);
      expect(cfg.token, 'tok_xyz_999');
      expect(PairingConfig.tryParseQrUri('https://example.com'), isNull);
    });

    test('Round-trip JSON de MapperProject preserva superfícies e vértices', () {
      final proj = MapperProject(
        name: 'show_teste',
        canvasWidth: 1280,
        canvasHeight: 720,
        surfaces: [
          MappedSurface.createDefault(id: 'q1', type: SurfaceType.quad, layer: 0),
          MappedSurface.createDefault(
              id: 'g1', type: SurfaceType.gridWarp, layer: 1, gridCols: 3, gridRows: 2),
        ],
      );
      final decoded = MapperProject.fromJson(proj.toJson());
      expect(decoded.name, 'show_teste');
      expect(decoded.surfaces.length, 2);
      expect(decoded.surfaces[0].vertices.length, 4);
      expect(decoded.surfaces[1].vertices.length, 12); // (3+1)*(2+1)
    });

    test('TranscodeProfile gera argumentos FFmpeg H.264 High + faststart para Pi 3 B+', () {
      final args = TranscodeProfile.hd720p30.buildFfmpegArgs('in.mov', 'out.mp4');
      expect(args, contains('libx264'));
      expect(args, contains('yuv420p'));
      expect(args, contains('+faststart'));
      expect(args, contains('-an'));
    });

    test('PiMapperState suporta Undo/Redo e Snap de vértice', () {
      final st = PiMapperState();
      expect(st.canUndo, isFalse);
      st.addSurface(SurfaceType.triangle);
      expect(st.project.surfaces.length, 2);
      expect(st.canUndo, isTrue);

      st.beginVertexDrag();
      st.updateVertexLive(st.selectedSurfaceId!, 0, const Vec2D(123.4, 247.8));
      // Snap 10px ativo por padrão -> 120.0, 250.0
      expect(st.selectedSurface!.vertices[0].x, 120.0);
      expect(st.selectedSurface!.vertices[0].y, 250.0);

      st.undo();
      expect(st.canRedo, isTrue);
      st.redo();
      expect(st.selectedSurface!.vertices[0].x, 120.0);
      st.dispose();
    });
  });

  testWidgets('Renderiza tela principal do PiMapperApp sem erros', (tester) async {
    tester.view.physicalSize = const Size(1280, 720);
    tester.view.devicePixelRatio = 1.0;
    addTearDown(tester.view.resetPhysicalSize);

    await tester.pumpWidget(const PiMapperApp());
    expect(find.text('PiMapper Control'), findsOneWidget);
    expect(find.text('Editor'), findsOneWidget);
    expect(find.text('Vídeos'), findsOneWidget);
  });
}
