package br.pimapper.pimapper_app

import android.content.Context
import android.net.ConnectivityManager
import android.net.Network
import android.net.NetworkCapabilities
import android.net.NetworkRequest
import android.net.wifi.WifiNetworkSpecifier
import android.os.Build
import io.flutter.embedding.android.FlutterActivity
import io.flutter.embedding.engine.FlutterEngine
import io.flutter.plugin.common.MethodChannel

/**
 * Canal nativo Android para conectar diretamente ao hotspot Wi-Fi do Raspberry Pi
 * via WifiNetworkSpecifier e forçar todo o tráfego do processo pela rede do Pi
 * mesmo sem acesso à internet (ConnectivityManager.bindProcessToNetwork).
 */
class MainActivity : FlutterActivity() {
    private val channelName = "br.pimapper/wifi_hotspot"
    private var activeCallback: ConnectivityManager.NetworkCallback? = null

    override fun configureFlutterEngine(flutterEngine: FlutterEngine) {
        super.configureFlutterEngine(flutterEngine)

        MethodChannel(flutterEngine.dartExecutor.binaryMessenger, channelName)
            .setMethodCallHandler { call, result ->
                when (call.method) {
                    "connectAndBind" -> {
                        val ssid = call.argument<String>("ssid") ?: ""
                        val password = call.argument<String>("password") ?: ""
                        if (ssid.isEmpty()) {
                            result.error("INVALID_ARGS", "SSID obrigatorio", null)
                            return@setMethodCallHandler
                        }
                        connectToPiHotspot(ssid, password, result)
                    }
                    "unbind" -> {
                        unbindNetwork()
                        result.success(true)
                    }
                    else -> result.notImplemented()
                }
            }
    }

    private fun connectToPiHotspot(ssid: String, password: String, result: MethodChannel.Result) {
        val cm = getSystemService(Context.CONNECTIVITY_SERVICE) as ConnectivityManager
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.Q) {
            result.error("UNSUPPORTED_API", "WifiNetworkSpecifier requer Android 10+ (API 29+)", null)
            return
        }

        unbindNetwork()

        val specifier = WifiNetworkSpecifier.Builder()
            .setSsid(ssid)
            .setWpa2Passphrase(password)
            .build()

        val request = NetworkRequest.Builder()
            .addTransportType(NetworkCapabilities.TRANSPORT_WIFI)
            .removeCapability(NetworkCapabilities.NET_CAPABILITY_INTERNET)
            .setNetworkSpecifier(specifier)
            .build()

        var replied = false
        val callback = object : ConnectivityManager.NetworkCallback() {
            override fun onAvailable(network: Network) {
                // Força todo o tráfego HTTP/WS do app pela rede Wi-Fi do Raspberry Pi
                cm.bindProcessToNetwork(network)
                if (!replied) {
                    replied = true
                    runOnUiThread { result.success(true) }
                }
            }

            override fun onUnavailable() {
                if (!replied) {
                    replied = true
                    runOnUiThread {
                        result.error("UNAVAILABLE", "Nao foi possivel conectar ao hotspot $ssid", null)
                    }
                }
            }

            override fun onLost(network: Network) {
                cm.bindProcessToNetwork(null)
            }
        }

        activeCallback = callback
        cm.requestNetwork(request, callback)
    }

    private fun unbindNetwork() {
        val cm = getSystemService(Context.CONNECTIVITY_SERVICE) as ConnectivityManager
        cm.bindProcessToNetwork(null)
        activeCallback?.let {
            try {
                cm.unregisterNetworkCallback(it)
            } catch (_: Exception) {
            }
        }
        activeCallback = null
    }

    override fun onDestroy() {
        unbindNetwork()
        super.onDestroy()
    }
}
