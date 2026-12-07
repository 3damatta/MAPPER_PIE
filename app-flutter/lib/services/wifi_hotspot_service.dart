import 'dart:async';
import 'dart:io';

import 'package:flutter/services.dart';
import 'package:multicast_dns/multicast_dns.dart';

/// Serviço de conexão Wi-Fi ao hotspot do Raspberry Pi (Android WifiNetworkSpecifier + bindProcessToNetwork)
/// e descoberta local via mDNS (_pimapper._tcp / pimapper.local).
class WifiHotspotService {
  static const _channel = MethodChannel('br.pimapper/wifi_hotspot');

  /// Conecta ao hotspot Wi-Fi do Pi e força o tráfego do processo pela rede sem internet (Android 10+).
  Future<bool> connectAndBindHotspot({
    required String ssid,
    required String password,
  }) async {
    if (!Platform.isAndroid) {
      return true; // Em iOS/desktop o usuário conecta via Ajustes ou NEHotspotConfiguration
    }
    try {
      final ok = await _channel.invokeMethod<bool>('connectAndBind', {
        'ssid': ssid,
        'password': password,
      });
      return ok ?? false;
    } on PlatformException {
      return false;
    } on MissingPluginException {
      return false;
    }
  }

  Future<void> unbind() async {
    if (!Platform.isAndroid) return;
    try {
      await _channel.invokeMethod<bool>('unbind');
    } catch (_) {}
  }

  /// Descobre o IP do Raspberry Pi via mDNS (_pimapper._tcp) com fallback para 192.168.4.1.
  Future<String> discoverPiHost({Duration timeout = const Duration(seconds: 3)}) async {
    final client = MDnsClient();
    try {
      await client.start();
      await for (final ptr in client
          .lookup<PtrResourceRecord>(ResourceRecordQuery.serverPointer('_pimapper._tcp.local'))
          .timeout(timeout)) {
        await for (final srv in client
            .lookup<SrvResourceRecord>(ResourceRecordQuery.service(ptr.domainName))
            .timeout(timeout)) {
          await for (final ip in client
              .lookup<IPAddressResourceRecord>(ResourceRecordQuery.addressIPv4(srv.target))
              .timeout(timeout)) {
            return ip.address.address;
          }
        }
      }
    } catch (_) {
      // Fallback silencioso para o IP fixo do hotspot
    } finally {
      client.stop();
    }
    return '192.168.4.1';
  }
}
