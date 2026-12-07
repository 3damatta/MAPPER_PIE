import 'dart:convert';
import 'dart:math' as math;

const int kProtocolVersion = 1;

enum SurfaceType { triangle, quad, gridWarp, hexagon, circle }

enum SourceType { none, video, image, testPattern }

enum TestPatternMode { off, grid, colorBars }

String surfaceTypeToWire(SurfaceType t) {
  switch (t) {
    case SurfaceType.triangle:
      return 'triangle';
    case SurfaceType.quad:
      return 'quad';
    case SurfaceType.gridWarp:
      return 'grid_warp';
    case SurfaceType.hexagon:
      return 'hexagon';
    case SurfaceType.circle:
      return 'circle';
  }
}

SurfaceType surfaceTypeFromWire(String s) {
  switch (s) {
    case 'triangle':
      return SurfaceType.triangle;
    case 'grid_warp':
    case 'grid':
      return SurfaceType.gridWarp;
    case 'hexagon':
      return SurfaceType.hexagon;
    case 'circle':
      return SurfaceType.circle;
    default:
      return SurfaceType.quad;
  }
}

String sourceTypeToWire(SourceType t) {
  switch (t) {
    case SourceType.none:
      return 'none';
    case SourceType.video:
      return 'video';
    case SourceType.image:
      return 'image';
    case SourceType.testPattern:
      return 'test_pattern';
  }
}

SourceType sourceTypeFromWire(String s) {
  switch (s) {
    case 'video':
      return SourceType.video;
    case 'image':
      return SourceType.image;
    case 'test_pattern':
      return SourceType.testPattern;
    default:
      return SourceType.none;
  }
}

class Vec2D {
  final double x;
  final double y;

  const Vec2D(this.x, this.y);

  Vec2D copyWith({double? x, double? y}) => Vec2D(x ?? this.x, y ?? this.y);

  Map<String, dynamic> toJson() => {'x': x, 'y': y};
  Map<String, dynamic> toUvJson() => {'u': x, 'v': y};

  factory Vec2D.fromJson(Map<String, dynamic> j) => Vec2D(
        ((j['x'] ?? j['u'] ?? 0) as num).toDouble(),
        ((j['y'] ?? j['v'] ?? 0) as num).toDouble(),
      );
}

class MappedSurface {
  final String id;
  final String name;
  final SurfaceType type;
  final int layer;
  final bool visible;
  final double opacity;
  final double brightness;
  final bool perspectiveWarp;
  final int gridCols;
  final int gridRows;
  final SourceType sourceType;
  final String sourcePath;
  final bool loop;
  final double volume;
  final List<Vec2D> vertices;
  final List<Vec2D> texCoords;

  const MappedSurface({
    required this.id,
    required this.name,
    required this.type,
    this.layer = 0,
    this.visible = true,
    this.opacity = 1.0,
    this.brightness = 1.0,
    this.perspectiveWarp = true,
    this.gridCols = 2,
    this.gridRows = 2,
    this.sourceType = SourceType.none,
    this.sourcePath = '',
    this.loop = true,
    this.volume = 1.0,
    required this.vertices,
    required this.texCoords,
  });

  factory MappedSurface.createDefault({
    required String id,
    required SurfaceType type,
    double canvasWidth = 1280,
    double canvasHeight = 720,
    int layer = 0,
    int gridCols = 2,
    int gridRows = 2,
  }) {
    final cx = canvasWidth * 0.5;
    final cy = canvasHeight * 0.5;
    final hw = canvasWidth * 0.25;
    final hh = canvasHeight * 0.25;

    final verts = <Vec2D>[];
    final uvs = <Vec2D>[];

    switch (type) {
      case SurfaceType.triangle:
        verts.addAll([Vec2D(cx, cy - hh), Vec2D(cx + hw, cy + hh), Vec2D(cx - hw, cy + hh)]);
        uvs.addAll([const Vec2D(0.5, 0), const Vec2D(1, 1), const Vec2D(0, 1)]);
      case SurfaceType.quad:
      case SurfaceType.circle:
        verts.addAll([
          Vec2D(cx - hw, cy - hh),
          Vec2D(cx + hw, cy - hh),
          Vec2D(cx + hw, cy + hh),
          Vec2D(cx - hw, cy + hh),
        ]);
        uvs.addAll([const Vec2D(0, 0), const Vec2D(1, 0), const Vec2D(1, 1), const Vec2D(0, 1)]);
      case SurfaceType.gridWarp:
        final x0 = canvasWidth * 0.25;
        final y0 = canvasHeight * 0.25;
        final w = canvasWidth * 0.5;
        final h = canvasHeight * 0.5;
        for (int r = 0; r <= gridRows; r++) {
          final v = r / gridRows;
          for (int c = 0; c <= gridCols; c++) {
            final u = c / gridCols;
            verts.add(Vec2D(x0 + u * w, y0 + v * h));
            uvs.add(Vec2D(u, v));
          }
        }
      case SurfaceType.hexagon:
        final rad = math.min(hw, hh);
        verts.add(Vec2D(cx, cy));
        uvs.add(const Vec2D(0.5, 0.5));
        for (int i = 0; i < 6; i++) {
          final ang = (math.pi / 3.0) * i - math.pi * 0.5;
          final dx = math.cos(ang);
          final dy = math.sin(ang);
          verts.add(Vec2D(cx + dx * rad, cy + dy * rad));
          uvs.add(Vec2D(0.5 + dx * 0.5, 0.5 + dy * 0.5));
        }
    }

    return MappedSurface(
      id: id,
      name: id,
      type: type,
      layer: layer,
      gridCols: gridCols,
      gridRows: gridRows,
      perspectiveWarp: type == SurfaceType.quad || type == SurfaceType.circle,
      vertices: verts,
      texCoords: uvs,
    );
  }

  MappedSurface copyWith({
    String? name,
    int? layer,
    bool? visible,
    double? opacity,
    double? brightness,
    bool? perspectiveWarp,
    SourceType? sourceType,
    String? sourcePath,
    bool? loop,
    double? volume,
    List<Vec2D>? vertices,
    List<Vec2D>? texCoords,
  }) {
    return MappedSurface(
      id: id,
      name: name ?? this.name,
      type: type,
      layer: layer ?? this.layer,
      visible: visible ?? this.visible,
      opacity: opacity ?? this.opacity,
      brightness: brightness ?? this.brightness,
      perspectiveWarp: perspectiveWarp ?? this.perspectiveWarp,
      gridCols: gridCols,
      gridRows: gridRows,
      sourceType: sourceType ?? this.sourceType,
      sourcePath: sourcePath ?? this.sourcePath,
      loop: loop ?? this.loop,
      volume: volume ?? this.volume,
      vertices: vertices ?? List<Vec2D>.from(this.vertices),
      texCoords: texCoords ?? List<Vec2D>.from(this.texCoords),
    );
  }

  Map<String, dynamic> toJson() => {
        'id': id,
        'name': name,
        'type': surfaceTypeToWire(type),
        'layer': layer,
        'visible': visible,
        'opacity': opacity,
        'brightness': brightness,
        'perspectiveWarp': perspectiveWarp,
        'gridCols': gridCols,
        'gridRows': gridRows,
        'sourceType': sourceTypeToWire(sourceType),
        'sourcePath': sourcePath,
        'loop': loop,
        'volume': volume,
        'vertices': vertices.map((v) => v.toJson()).toList(),
        'texCoords': texCoords.map((t) => t.toUvJson()).toList(),
      };

  factory MappedSurface.fromJson(Map<String, dynamic> j) => MappedSurface(
        id: (j['id'] ?? 'surf_0') as String,
        name: (j['name'] ?? j['id'] ?? 'surf_0') as String,
        type: surfaceTypeFromWire((j['type'] ?? 'quad') as String),
        layer: ((j['layer'] ?? 0) as num).toInt(),
        visible: (j['visible'] ?? true) as bool,
        opacity: ((j['opacity'] ?? 1.0) as num).toDouble(),
        brightness: ((j['brightness'] ?? 1.0) as num).toDouble(),
        perspectiveWarp: (j['perspectiveWarp'] ?? true) as bool,
        gridCols: ((j['gridCols'] ?? 2) as num).toInt(),
        gridRows: ((j['gridRows'] ?? 2) as num).toInt(),
        sourceType: sourceTypeFromWire((j['sourceType'] ?? 'none') as String),
        sourcePath: (j['sourcePath'] ?? '') as String,
        loop: (j['loop'] ?? true) as bool,
        volume: ((j['volume'] ?? 1.0) as num).toDouble(),
        vertices: ((j['vertices'] as List?) ?? const [])
            .map((e) => Vec2D.fromJson(Map<String, dynamic>.from(e as Map)))
            .toList(),
        texCoords: ((j['texCoords'] as List?) ?? const [])
            .map((e) => Vec2D.fromJson(Map<String, dynamic>.from(e as Map)))
            .toList(),
      );
}

class MapperProject {
  final int version;
  final String name;
  final int canvasWidth;
  final int canvasHeight;
  final List<MappedSurface> surfaces;

  const MapperProject({
    this.version = 1,
    this.name = 'default',
    this.canvasWidth = 1280,
    this.canvasHeight = 720,
    this.surfaces = const [],
  });

  MapperProject copyWith({
    String? name,
    int? canvasWidth,
    int? canvasHeight,
    List<MappedSurface>? surfaces,
  }) {
    return MapperProject(
      version: version,
      name: name ?? this.name,
      canvasWidth: canvasWidth ?? this.canvasWidth,
      canvasHeight: canvasHeight ?? this.canvasHeight,
      surfaces: surfaces ?? this.surfaces,
    );
  }

  Map<String, dynamic> toJson() => {
        'version': version,
        'name': name,
        'canvasWidth': canvasWidth,
        'canvasHeight': canvasHeight,
        'surfaces': surfaces.map((s) => s.toJson()).toList(),
      };

  String toPrettyJson() => const JsonEncoder.withIndent('  ').convert(toJson());

  factory MapperProject.fromJson(Map<String, dynamic> j) => MapperProject(
        version: ((j['version'] ?? 1) as num).toInt(),
        name: (j['name'] ?? 'default') as String,
        canvasWidth: ((j['canvasWidth'] ?? 1280) as num).toInt(),
        canvasHeight: ((j['canvasHeight'] ?? 720) as num).toInt(),
        surfaces: ((j['surfaces'] as List?) ?? const [])
            .map((e) => MappedSurface.fromJson(Map<String, dynamic>.from(e as Map)))
            .toList(),
      );
}

class PairingConfig {
  final String ssid;
  final String password;
  final String host;
  final int port;
  final String token;

  const PairingConfig({
    this.ssid = 'PiMapper',
    this.password = '',
    this.host = '192.168.4.1',
    this.port = 8080,
    this.token = '',
  });

  String get httpBaseUrl => 'http://$host:$port';
  String get wsUrl => 'ws://$host:$port/ws?token=${Uri.encodeQueryComponent(token)}';

  static PairingConfig? tryParseQrUri(String raw) {
    final uri = Uri.tryParse(raw.trim());
    if (uri == null || uri.scheme != 'pimapper' || uri.host != 'connect') {
      return null;
    }
    final q = uri.queryParameters;
    final token = q['token'] ?? '';
    if (token.isEmpty) return null;
    return PairingConfig(
      ssid: q['ssid'] ?? 'PiMapper',
      password: q['pass'] ?? '',
      host: q['host'] ?? '192.168.4.1',
      port: int.tryParse(q['port'] ?? '8080') ?? 8080,
      token: token,
    );
  }
}

class PiStatus {
  final double cpuPercent;
  final double tempCelsius;
  final int freeDiskBytes;
  final int ramUsedMb;
  final double fps;
  final String activeVideo;

  const PiStatus({
    this.cpuPercent = 0,
    this.tempCelsius = 0,
    this.freeDiskBytes = 0,
    this.ramUsedMb = 0,
    this.fps = 0,
    this.activeVideo = '',
  });

  double get freeDiskGb => freeDiskBytes / (1024 * 1024 * 1024);

  factory PiStatus.fromJson(Map<String, dynamic> j) => PiStatus(
        cpuPercent: ((j['cpuPercent'] ?? 0) as num).toDouble(),
        tempCelsius: ((j['tempCelsius'] ?? 0) as num).toDouble(),
        freeDiskBytes: ((j['freeDiskBytes'] ?? 0) as num).toInt(),
        ramUsedMb: ((j['ramUsedMb'] ?? 0) as num).toInt(),
        fps: ((j['fps'] ?? 0) as num).toDouble(),
        activeVideo: (j['activeVideo'] ?? '') as String,
      );
}

class RemoteMediaItem {
  final String name;
  final int sizeBytes;
  final int mtime;

  const RemoteMediaItem({
    required this.name,
    required this.sizeBytes,
    this.mtime = 0,
  });

  double get sizeMb => sizeBytes / (1024 * 1024);

  factory RemoteMediaItem.fromJson(Map<String, dynamic> j) => RemoteMediaItem(
        name: (j['name'] ?? '') as String,
        sizeBytes: ((j['size'] ?? 0) as num).toInt(),
        mtime: ((j['mtime'] ?? 0) as num).toInt(),
      );
}

/// Perfis de transcodificação otimizados para o decodificador HW H.264 do VideoCore IV (Pi 3 B+).
class TranscodeProfile {
  final String id;
  final String label;
  final int width;
  final int height;
  final int fps;
  final int maxBitrateKbps;
  final bool includeAudio;

  const TranscodeProfile({
    required this.id,
    required this.label,
    required this.width,
    required this.height,
    this.fps = 30,
    required this.maxBitrateKbps,
    this.includeAudio = false,
  });

  static const hd720p30 = TranscodeProfile(
    id: '720p30',
    label: '720p @ 30 fps (Recomendado Pi 3 B+)',
    width: 1280,
    height: 720,
    fps: 30,
    maxBitrateKbps: 4000,
    includeAudio: false,
  );

  static const fhd1080p30 = TranscodeProfile(
    id: '1080p30',
    label: '1080p @ 30 fps (1 stream simultâneo)',
    width: 1920,
    height: 1080,
    fps: 30,
    maxBitrateKbps: 8000,
    includeAudio: false,
  );

  List<String> buildFfmpegArgs(String inputPath, String outputPath) {
    return [
      '-y',
      '-i',
      inputPath,
      '-vf',
      'scale=$width:$height:force_original_aspect_ratio=decrease,pad=$width:$height:(ow-iw)/2:(oh-ih)/2,fps=$fps',
      '-c:v',
      'libx264',
      '-profile:v',
      'high',
      '-level',
      '4.1',
      '-pix_fmt',
      'yuv420p',
      '-b:v',
      '${maxBitrateKbps}k',
      '-maxrate',
      '${maxBitrateKbps}k',
      '-bufsize',
      '${maxBitrateKbps * 2}k',
      '-movflags',
      '+faststart',
      if (includeAudio) ...['-c:a', 'aac', '-b:a', '128k', '-ac', '2'] else '-an',
      outputPath,
    ];
  }
}
