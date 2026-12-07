import 'dart:async';
import 'dart:collection';
import 'dart:convert';

import 'package:web_socket_channel/web_socket_channel.dart';

import '../models/protocol_models.dart';

enum WsConnectionStatus { disconnected, connecting, connected }

/// Cliente WebSocket do PiMapper com:
/// - Heartbeat (ping a cada 5 s) e medição de latência (RTT em ms)
/// - Reconexão automática (< 5 s)
/// - Fila de comandos pendentes para reenvio após reconexão
/// - Throttling de vértices (~30 msgs/s = 33 ms) para arraste suave
class PiWsClient {
  PairingConfig config;
  final void Function(WsConnectionStatus status)? onStatusChanged;
  final void Function(int latencyMs)? onLatencyUpdated;
  final void Function(Map<String, dynamic> message)? onMessage;
  final void Function()? onReconnected;

  WebSocketChannel? _channel;
  StreamSubscription? _sub;
  Timer? _heartbeatTimer;
  Timer? _reconnectTimer;
  Timer? _vertexThrottleTimer;

  WsConnectionStatus _status = WsConnectionStatus.disconnected;
  bool _manualClose = false;
  int _reqSeq = 0;
  int _reconnectAttempt = 0;
  DateTime? _lastPingSentAt;

  final Queue<Map<String, dynamic>> _pendingQueue = Queue<Map<String, dynamic>>();
  Map<String, dynamic>? _queuedVertexDelta;

  PiWsClient(
    this.config, {
    this.onStatusChanged,
    this.onLatencyUpdated,
    this.onMessage,
    this.onReconnected,
  });

  WsConnectionStatus get status => _status;

  void _setStatus(WsConnectionStatus s) {
    if (_status != s) {
      _status = s;
      onStatusChanged?.call(s);
    }
  }

  Future<void> connect() async {
    _manualClose = false;
    _reconnectTimer?.cancel();
    _setStatus(WsConnectionStatus.connecting);

    try {
      final ws = WebSocketChannel.connect(Uri.parse(config.wsUrl));
      await ws.ready.timeout(const Duration(seconds: 4));
      _channel = ws;
      _reconnectAttempt = 0;
      _setStatus(WsConnectionStatus.connected);

      _sub = ws.stream.listen(
        _handleIncoming,
        onDone: _handleDisconnected,
        onError: (_) => _handleDisconnected(),
        cancelOnError: true,
      );

      _startHeartbeat();
      _flushQueue();
      onReconnected?.call();
    } catch (_) {
      _handleDisconnected();
    }
  }

  void _handleIncoming(dynamic raw) {
    if (raw is! String) return;
    try {
      final decoded = jsonDecode(raw);
      if (decoded is! Map<String, dynamic>) return;
      if (decoded['type'] == 'pong' && _lastPingSentAt != null) {
        final rtt = DateTime.now().difference(_lastPingSentAt!).inMilliseconds;
        onLatencyUpdated?.call(rtt);
      }
      onMessage?.call(decoded);
    } catch (_) {}
  }

  void _handleDisconnected() {
    _heartbeatTimer?.cancel();
    _sub?.cancel();
    _sub = null;
    _channel = null;
    _setStatus(WsConnectionStatus.disconnected);

    if (!_manualClose) {
      // Backoff curto: 1s, 2s, 3s (meta de reconexão < 5 s)
      _reconnectAttempt = (_reconnectAttempt + 1).clamp(1, 3);
      _reconnectTimer?.cancel();
      _reconnectTimer = Timer(Duration(seconds: _reconnectAttempt), connect);
    }
  }

  void _startHeartbeat() {
    _heartbeatTimer?.cancel();
    _heartbeatTimer = Timer.periodic(const Duration(seconds: 5), (_) {
      if (_status == WsConnectionStatus.connected) {
        _lastPingSentAt = DateTime.now();
        sendCommand('ping', const {});
      }
    });
  }

  String sendCommand(String type, Map<String, dynamic> payload) {
    final id = 'req_${++_reqSeq}';
    final envelope = {
      'v': kProtocolVersion,
      'id': id,
      'type': type,
      'payload': payload,
    };

    if (_status == WsConnectionStatus.connected && _channel != null) {
      try {
        _channel!.sink.add(jsonEncode(envelope));
      } catch (_) {
        _enqueue(envelope);
      }
    } else if (type != 'ping') {
      _enqueue(envelope);
    }
    return id;
  }

  /// Envia atualização de vértice com throttling de ~30 msgs/s (33 ms).
  void sendVertexDeltaThrottled({
    required String surfaceId,
    required int index,
    double? x,
    double? y,
    double? u,
    double? v,
  }) {
    _queuedVertexDelta = {
      'id': surfaceId,
      'index': index,
      if (x != null) 'x': x,
      if (y != null) 'y': y,
      if (u != null) 'u': u,
      if (v != null) 'v': v,
    };

    if (_vertexThrottleTimer?.isActive ?? false) return;
    _flushVertexDelta();
    _vertexThrottleTimer = Timer(const Duration(milliseconds: 33), () {
      if (_queuedVertexDelta != null) {
        _flushVertexDelta();
      }
    });
  }

  void _flushVertexDelta() {
    final delta = _queuedVertexDelta;
    _queuedVertexDelta = null;
    if (delta != null) {
      sendCommand('surface_vertices_delta', delta);
    }
  }

  void _enqueue(Map<String, dynamic> envelope) {
    if (_pendingQueue.length >= 64) {
      _pendingQueue.removeFirst();
    }
    _pendingQueue.addLast(envelope);
  }

  void _flushQueue() {
    if (_channel == null) return;
    while (_pendingQueue.isNotEmpty) {
      final msg = _pendingQueue.removeFirst();
      try {
        _channel!.sink.add(jsonEncode(msg));
      } catch (_) {
        _pendingQueue.addFirst(msg);
        break;
      }
    }
  }

  Future<void> disconnect() async {
    _manualClose = true;
    _heartbeatTimer?.cancel();
    _reconnectTimer?.cancel();
    _vertexThrottleTimer?.cancel();
    await _sub?.cancel();
    await _channel?.sink.close();
    _channel = null;
    _setStatus(WsConnectionStatus.disconnected);
  }
}
