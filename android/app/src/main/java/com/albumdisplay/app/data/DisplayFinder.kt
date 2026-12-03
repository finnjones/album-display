package com.albumdisplay.app.data

import android.content.Context
import android.net.nsd.NsdManager
import android.net.nsd.NsdServiceInfo
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.channels.awaitClose
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.callbackFlow
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock

/** [name] is the TXT "name" record (AlbumDisplay-XXXX). [host] is "ip" or "ip:port" (port omitted when 80). */
data class FoundDisplay(val name: String, val host: String)

interface DisplayFinder {
    /** Emits each display found; completes after [timeoutMs]. */
    fun find(timeoutMs: Long = 5000): Flow<FoundDisplay>
}

/** mDNS: service _albumdisplay._tcp, TXT name=<AlbumDisplay-XXXX>, api=1. */
class NsdDisplayFinder(context: Context) : DisplayFinder {
    private val nsd = context.applicationContext.getSystemService(Context.NSD_SERVICE) as NsdManager

    @Suppress("DEPRECATION")
    override fun find(timeoutMs: Long): Flow<FoundDisplay> = callbackFlow {
        // NsdManager (<= Android 13) can resolve only one service at a time: serialise.
        val resolveLock = Mutex()

        suspend fun resolve(info: NsdServiceInfo): NsdServiceInfo? {
            val out = CompletableDeferred<NsdServiceInfo?>()
            nsd.resolveService(info, object : NsdManager.ResolveListener {
                override fun onResolveFailed(s: NsdServiceInfo, errorCode: Int) { out.complete(null) }
                override fun onServiceResolved(s: NsdServiceInfo) { out.complete(s) }
            })
            return out.await()
        }

        val listener = object : NsdManager.DiscoveryListener {
            override fun onDiscoveryStarted(serviceType: String) {}
            override fun onDiscoveryStopped(serviceType: String) {}
            override fun onStartDiscoveryFailed(serviceType: String, errorCode: Int) { close() }
            override fun onStopDiscoveryFailed(serviceType: String, errorCode: Int) {}
            override fun onServiceLost(s: NsdServiceInfo) {}
            override fun onServiceFound(s: NsdServiceInfo) {
                launch {
                    val r = resolveLock.withLock { resolve(s) } ?: return@launch
                    val ip = r.host?.hostAddress ?: return@launch
                    val txtName = r.attributes?.get("name")?.toString(Charsets.UTF_8)
                    val name = txtName?.takeIf { it.isNotEmpty() } ?: r.serviceName
                    val host = if (r.port == 80 || r.port <= 0) ip else "$ip:${r.port}"
                    trySend(FoundDisplay(name, host))
                }
            }
        }
        nsd.discoverServices("_albumdisplay._tcp.", NsdManager.PROTOCOL_DNS_SD, listener)
        launch { delay(timeoutMs); close() }
        awaitClose { runCatching { nsd.stopServiceDiscovery(listener) } }
    }
}
