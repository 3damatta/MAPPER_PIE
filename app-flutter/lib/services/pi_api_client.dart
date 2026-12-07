import 'dart:async';
import 'dart:convert';
import 'dart:io';

import 'package:crypto/crypto.dart';
import 'package:http/http.dart' as http;

import '../models/protocol_models.dart';

class UploadProgress {
  final String filename;
  final int sentBytes;
  final int totalBytes;
  final double speedMBps;
  final bool completed;
  final bool cancelled;
  final String? error;

  const UploadProgress({
    required this.filename,
    required this.sentBytes,
    required this.totalBytes,
    this.speedMBps = 0,
    this.completed = false,
    this.cancelled = false,
    this.error,
  });

  double get fraction => totalBytes > 0 ? (sentBytes / totalBytes).clamp(0.0, 1.0) : 0.0;
}

class UploadCancelToken {
  bool _cancelled = false;
  bool get isCancelled => _cancelled;
  void cancel() => _cancelled = true;
}

/// Cliente HTTP REST do PiMapper com suporte a upload resumível (Content-Range + SHA-256).
class PiApiClient {
  PairingConfig config;
  final http.Client _client;

  PiApiClient(this.config, {http.Client? client}) : _client = client ?? http.Client();

  Map<String, String> get _authHeaders => {
        'Authorization': 'Bearer ${config.token}',
      };

  Future<bool> checkHealth() async {
    try {
      final res = await _client
          .get(Uri.parse('${config.httpBaseUrl}/api/health'))
          .timeout(const Duration(seconds: 3));
      return res.statusCode == 200;
    } catch (_) {
      return false;
    }
  }

  Future<PiStatus> getStatus() async {
    final res = await _client
        .get(Uri.parse('${config.httpBaseUrl}/api/status'), headers: _authHeaders)
        .timeout(const Duration(seconds: 5));
    if (res.statusCode != 200) {
      throw HttpException('Erro ao consultar status (HTTP ${res.statusCode})');
    }
    return PiStatus.fromJson(jsonDecode(res.body) as Map<String, dynamic>);
  }

  Future<List<RemoteMediaItem>> listVideos() async {
    final res = await _client
        .get(Uri.parse('${config.httpBaseUrl}/api/videos'), headers: _authHeaders)
        .timeout(const Duration(seconds: 5));
    if (res.statusCode != 200) {
      throw HttpException('Erro ao listar vídeos (HTTP ${res.statusCode})');
    }
    final data = jsonDecode(res.body) as Map<String, dynamic>;
    final items = (data['items'] as List?) ?? const [];
    return items.map((e) => RemoteMediaItem.fromJson(Map<String, dynamic>.from(e as Map))).toList();
  }

  Future<void> deleteVideo(String name) async {
    final res = await _client
        .delete(Uri.parse('${config.httpBaseUrl}/api/videos/${Uri.encodeComponent(name)}'),
            headers: _authHeaders)
        .timeout(const Duration(seconds: 5));
    if (res.statusCode != 200) {
      throw HttpException('Falha ao apagar vídeo (HTTP ${res.statusCode})');
    }
  }

  Future<List<RemoteMediaItem>> listProjects() async {
    final res = await _client
        .get(Uri.parse('${config.httpBaseUrl}/api/projects'), headers: _authHeaders)
        .timeout(const Duration(seconds: 5));
    if (res.statusCode != 200) {
      throw HttpException('Erro ao listar projetos (HTTP ${res.statusCode})');
    }
    final data = jsonDecode(res.body) as Map<String, dynamic>;
    final items = (data['items'] as List?) ?? const [];
    return items.map((e) => RemoteMediaItem.fromJson(Map<String, dynamic>.from(e as Map))).toList();
  }

  Future<void> postSystemAction(String action) async {
    final res = await _client
        .post(Uri.parse('${config.httpBaseUrl}/api/system/$action'), headers: _authHeaders)
        .timeout(const Duration(seconds: 5));
    if (res.statusCode != 200 && res.statusCode != 202) {
      throw HttpException('Falha no comando $action (HTTP ${res.statusCode})');
    }
  }

  /// Envia vídeo em chunks (1 MB) com cabeçalho Content-Range, checksum SHA-256 final,
  /// suporte a cancelamento e retomada a partir de [resumeOffset].
  Future<int> uploadVideoResumable({
    required File file,
    required String remoteName,
    int chunkSize = 1024 * 1024,
    int resumeOffset = 0,
    UploadCancelToken? cancelToken,
    void Function(UploadProgress)? onProgress,
  }) async {
    final total = await file.length();
    if (total == 0) {
      throw const HttpException('Arquivo de vídeo vazio');
    }

    // Calcula SHA-256 antes do envio final para integridade garantida no Pi
    final digest = await sha256.bind(file.openRead()).first;
    final shaHex = digest.toString();

    final raf = await file.open(mode: FileMode.read);
    final sw = Stopwatch()..start();
    int offset = resumeOffset.clamp(0, total);
    final int initialOffset = offset;

    try {
      while (offset < total) {
        if (cancelToken?.isCancelled == true) {
          onProgress?.call(UploadProgress(
            filename: remoteName,
            sentBytes: offset,
            totalBytes: total,
            cancelled: true,
          ));
          return offset;
        }

        final remaining = total - offset;
        final currentChunkSize = remaining < chunkSize ? remaining : chunkSize;
        await raf.setPosition(offset);
        final bytes = await raf.read(currentChunkSize);
        final end = offset + bytes.length - 1;
        final isLast = (offset + bytes.length) >= total;

        final headers = <String, String>{
          ..._authHeaders,
          'Content-Type': 'application/octet-stream',
          'Content-Range': 'bytes $offset-$end/$total',
          if (isLast) 'X-Content-SHA256': shaHex,
        };

        final req = http.Request(
          'PUT',
          Uri.parse('${config.httpBaseUrl}/api/videos/${Uri.encodeComponent(remoteName)}'),
        )
          ..headers.addAll(headers)
          ..bodyBytes = bytes;

        final streamed = await _client.send(req).timeout(const Duration(seconds: 30));
        final res = await http.Response.fromStream(streamed);

        if (res.statusCode != 200 && res.statusCode != 201 && res.statusCode != 206) {
          throw HttpException('Upload rejeitado (HTTP ${res.statusCode}): ${res.body}');
        }

        offset += bytes.length;
        final elapsedSec = sw.elapsedMilliseconds / 1000.0;
        final speedMBps =
            elapsedSec > 0.05 ? ((offset - initialOffset) / (1024 * 1024)) / elapsedSec : 0.0;

        onProgress?.call(UploadProgress(
          filename: remoteName,
          sentBytes: offset,
          totalBytes: total,
          speedMBps: speedMBps,
          completed: isLast,
        ));
      }
      return offset;
    } finally {
      await raf.close();
    }
  }

  void dispose() => _client.close();
}
