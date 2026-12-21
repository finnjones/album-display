package com.albumdisplay.app.data

import android.content.Context
import android.net.nsd.NsdManager
import android.net.nsd.NsdServiceInfo
import android.net.wifi.WifiManager
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.channels.awaitClose
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.callbackFlow
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withTimeoutOrNull

/** [name] is the TXT "name" record (AlbumDisplay-XXXX). [host] is "ip" or "ip:port" (port omitted when 80). */
data class FoundDisplay(val name: String, val host: String)

interface DisplayFinder {
    /** Emits each display found; completes after [timeoutMs]. */
    fun find(timeoutMs: Long = 5000): Flow<FoundDisplay>
}

/** mDNS: service _albumdisplay._tcp, TXT name=<AlbumDisplay-XXXX>, api=1. */
class NsdDisplayFinder(context: Context) : DisplayFinder {
    private val nsd = context.applicationContext.getSystemService(Context.NSD_SERVICE) as NsdManager
    private val wifi = context.applicationContext.getSystemService(Context.WIFI_SERVICE) as? WifiManager

    @Suppress("DEPRECATION")
    override fun find(timeoutMs: Long): Flow<FoundDisplay> = callbackFlow {
        // NsdManager (<= Android 13) can resolve only one service at a time: serialise. It does not always answer
        // a resolve on a poor link, so each gets a time limit.
        val resolver = SerialResolver<NsdServiceInfo, NsdServiceInfo>(RESOLVE_MS) { info ->
            val out = CompletableDeferred<NsdServiceInfo?>()
            nsd.resolveService(info, object : NsdManager.ResolveListener {
                override fun onResolveFailed(s: NsdServiceInfo, errorCode: Int) { out.complete(null) }
                override fun onServiceResolved(s: NsdServiceInfo) { out.complete(s) }
            })
            out.await()
        }

        val listener = object : NsdManager.DiscoveryListener {
            override fun onDiscoveryStarted(serviceType: String) {}
            override fun onDiscoveryStopped(serviceType: String) {}
            override fun onStartDiscoveryFailed(serviceType: String, errorCode: Int) { close() }
            override fun onStopDiscoveryFailed(serviceType: String, errorCode: Int) {}
            override fun onServiceLost(s: NsdServiceInfo) {}
            override fun onServiceFound(s: NsdServiceInfo) {
                launch {
                    val r = resolver.resolve(s) ?: return@launch
                    val txtName = r.attributes?.get("name")?.toString(Charsets.UTF_8)
                    val name = txtName?.takeIf { it.isNotEmpty() } ?: r.serviceName
                    val addrs = if (android.os.Build.VERSION.SDK_INT >= 34) r.hostAddresses else listOfNotNull(r.host)
                    val host = formatHost(addrs, r.port) ?: return@launch
                    trySend(FoundDisplay(name, host))
                }
            }
        }
        nsd.discoverServices("_albumdisplay._tcp.", NsdManager.PROTOCOL_DNS_SD, listener)
        // Some phones' Wi-Fi drops multicast packets, and with them the display's mDNS answers, unless an app
        // holds this lock. Held only while the search runs; a phone that refuses it searches as before.
        val multicast = runCatching {
            wifi?.createMulticastLock("albumdisplay-find")?.apply {
                setReferenceCounted(false)
                acquire()
            }
        }.getOrNull()
        launch { delay(timeoutMs); close() }
        awaitClose {
            runCatching { nsd.stopServiceDiscovery(listener) }
            runCatching { multicast?.release() }
        }
    }

    private companion object { const val RESOLVE_MS = 2500L }
}

/**
 * Runs one look-up at a time, each for at most [limitMs]: one that never answers gives null and no longer
 * holds up the ones waiting behind it.
 */
internal class SerialResolver<S, R>(private val limitMs: Long, private val resolveOne: suspend (S) -> R?) {
    private val lock = Mutex()

    suspend fun resolve(s: S): R? = lock.withLock { withTimeoutOrNull(limitMs) { resolveOne(s) } }
}

/** "ip" or "ip:port" (port omitted when 80), preferring IPv4; IPv6 is bracketed and its zone id dropped. */
fun formatHost(addrs: List<java.net.InetAddress>, port: Int): String? {
    val a = addrs.firstOrNull { it is java.net.Inet4Address } ?: addrs.firstOrNull() ?: return null
    val ip = (a.hostAddress ?: return null).substringBefore('%')
    val h = if (ip.contains(':')) "[$ip]" else ip
    return if (port == 80 || port <= 0) h else "$h:$port"
}
