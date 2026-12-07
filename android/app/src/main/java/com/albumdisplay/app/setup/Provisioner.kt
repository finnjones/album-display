package com.albumdisplay.app.setup

import android.Manifest
import android.content.Context
import android.net.ConnectivityManager
import com.espressif.provisioning.DeviceConnectionEvent
import com.espressif.provisioning.ESPConstants
import com.espressif.provisioning.ESPDevice
import com.espressif.provisioning.ESPProvisionManager
import com.espressif.provisioning.WiFiAccessPoint
import com.espressif.provisioning.listeners.ProvisionListener
import com.espressif.provisioning.listeners.ResponseListener
import com.espressif.provisioning.listeners.WiFiScanListener
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.suspendCancellableCoroutine
import kotlinx.coroutines.withTimeoutOrNull
import org.greenrobot.eventbus.EventBus
import org.greenrobot.eventbus.Subscribe
import org.greenrobot.eventbus.ThreadMode
import kotlin.coroutines.resume

enum class ProvResult { Ok, WrongPassword, NetworkNotFound, Failed }

/** Everything the setup flow needs from the display's SoftAP provisioning channel. Android specifics live behind this. */
interface Provisioner {
    /** True when the system Location toggle is on (Android returns no Wi-Fi scan results when it is off). */
    fun locationEnabled(): Boolean
    /** SSIDs of nearby networks that start with the display's hotspot prefix, strongest first. */
    suspend fun scanHotspots(): List<String>
    /** Joins the display's WPA2 hotspot and binds this process to it. False if refused or the password is wrong. */
    suspend fun joinHotspot(ssid: String, password: String): Boolean
    /** Opens the Security 1 session with the proof-of-possession code. False if it is wrong. */
    suspend fun startSession(pop: String): Boolean
    /** Home Wi-Fi networks the display can see, strongest first. */
    suspend fun scanNetworks(): List<String>
    suspend fun sendWifi(ssid: String, password: String): ProvResult
    /** The 64-hex device key from the custom `device-key` endpoint, or null. */
    suspend fun readDeviceKey(): String?
    /** Closes the session and unbinds the process from the hotspot. Safe to call at any time. */
    fun leaveHotspot()
}

const val HOTSPOT_PREFIX = "AlbumDisplay-"
const val DEVICE_KEY_ENDPOINT = "device-key"

/**
 * Body for the device-key request; it must never be empty. The display's sec1_decrypt does malloc(0),
 * which returns NULL in ESP-IDF (ESP_ERR_NO_MEM); on the phone Cipher.update on empty input may return null.
 */
val DEVICE_KEY_REQUEST: ByteArray get() = byteArrayOf(0)

/** Runtime permissions needed before scanning for and joining the hotspot (C11). */
fun requiredSetupPermissions(sdk: Int): List<String> {
    // Wi-Fi scan results need fine location on every version (coarse is required alongside it on 12+).
    val location = listOf(Manifest.permission.ACCESS_FINE_LOCATION, Manifest.permission.ACCESS_COARSE_LOCATION)
    return if (sdk >= 33) location + Manifest.permission.NEARBY_WIFI_DEVICES else location // minSdk 29
}

/**
 * The scan path names the hotspot from the QR code, so it never searches for it: ESPDevice.connectWiFiDevice joins through
 * WifiNetworkSpecifier on API 29+ with no location check, so only NEARBY_WIFI_DEVICES (API 33+) is asked for.
 */
fun scanSetupPermissions(sdk: Int): List<String> =
    if (sdk >= 33) listOf(Manifest.permission.NEARBY_WIFI_DEVICES) else emptyList()

private val KEY_RE = Regex("[0-9a-f]{64}")

/** EventBus subscriber: the library posts connection results there. Must be public for EventBus's reflective invoke. */
class ConnectionWatcher(val result: CompletableDeferred<Boolean>) {
    @Subscribe(threadMode = ThreadMode.MAIN)
    fun onEvent(e: DeviceConnectionEvent) {
        when (e.eventType) {
            ESPConstants.EVENT_DEVICE_CONNECTED -> result.complete(true)
            ESPConstants.EVENT_DEVICE_CONNECTION_FAILED -> result.complete(false)
            ESPConstants.EVENT_DEVICE_DISCONNECTED -> result.complete(false)
        }
    }
}

/** Espressif SoftAP provisioning (lib-2.4.4): Security 1 with a PoP code, joined through WifiNetworkSpecifier. */
class EspProvisioner(context: Context) : Provisioner {
    private val ctx = context.applicationContext
    private val manager = ESPProvisionManager.getInstance(ctx)
    private var device: ESPDevice? = null

    override fun locationEnabled(): Boolean =
        (ctx.getSystemService(Context.LOCATION_SERVICE) as android.location.LocationManager).isLocationEnabled

    override suspend fun scanHotspots(): List<String> = withTimeoutOrNull(SCAN_TIMEOUT_MS) { suspendCancellableCoroutine<List<String>> { c ->
        manager.searchWiFiEspDevices(HOTSPOT_PREFIX, object : WiFiScanListener {
            override fun onWifiListReceived(list: ArrayList<WiFiAccessPoint>) {
                if (c.isActive) c.resume(list.sortedByDescending { it.rssi }.map { it.wifiName }.distinct())
            }
            override fun onWiFiScanFailed(e: Exception) { if (c.isActive) c.resume(emptyList()) }
        })
    } } ?: emptyList()

    override suspend fun joinHotspot(ssid: String, password: String): Boolean {
        leaveHotspot()
        val d = manager.createESPDevice(ESPConstants.TransportType.TRANSPORT_SOFTAP, ESPConstants.SecurityType.SECURITY_1)
        device = d
        val result = CompletableDeferred<Boolean>()
        val watcher = ConnectionWatcher(result)
        EventBus.getDefault().register(watcher)
        try {
            d.connectWiFiDevice(ssid, password) // binds the process to the hotspot network when it is available
            return withTimeoutOrNull(JOIN_TIMEOUT_MS) { result.await() } ?: false
        } finally {
            EventBus.getDefault().unregister(watcher)
        }
    }

    override suspend fun startSession(pop: String): Boolean {
        val d = device ?: return false
        d.proofOfPossession = pop
        return withTimeoutOrNull(SESSION_TIMEOUT_MS) {
            suspendCancellableCoroutine { c ->
                d.initSession(object : ResponseListener {
                    override fun onSuccess(data: ByteArray?) { if (c.isActive) c.resume(true) }
                    override fun onFailure(e: Exception?) { if (c.isActive) c.resume(false) }
                })
            }
        } ?: false
    }

    override suspend fun scanNetworks(): List<String> {
        val d = device ?: return emptyList()
        return withTimeoutOrNull(SCAN_TIMEOUT_MS) { suspendCancellableCoroutine<List<String>> { c ->
            d.scanNetworks(object : WiFiScanListener {
                override fun onWifiListReceived(list: ArrayList<WiFiAccessPoint>) {
                    if (c.isActive) c.resume(list.sortedByDescending { it.rssi }.map { it.wifiName }.filter { it.isNotBlank() }.distinct())
                }
                override fun onWiFiScanFailed(e: Exception) { if (c.isActive) c.resume(emptyList()) }
            })
        } } ?: emptyList()
    }

    override suspend fun sendWifi(ssid: String, password: String): ProvResult {
        val d = device ?: return ProvResult.Failed
        return withTimeoutOrNull(PROVISION_TIMEOUT_MS) {
            suspendCancellableCoroutine { c ->
                fun done(r: ProvResult) { if (c.isActive) c.resume(r) }
                d.provision(ssid, password, object : ProvisionListener {
                    override fun createSessionFailed(e: Exception?) = done(ProvResult.Failed)
                    override fun wifiConfigSent() {}
                    override fun wifiConfigFailed(e: Exception?) = done(ProvResult.Failed)
                    override fun wifiConfigApplied() {}
                    override fun wifiConfigApplyFailed(e: Exception?) = done(ProvResult.Failed)
                    override fun provisioningFailedFromDevice(reason: ESPConstants.ProvisionFailureReason?) = done(
                        when (reason) {
                            ESPConstants.ProvisionFailureReason.AUTH_FAILED -> ProvResult.WrongPassword
                            ESPConstants.ProvisionFailureReason.NETWORK_NOT_FOUND -> ProvResult.NetworkNotFound
                            else -> ProvResult.Failed
                        },
                    )
                    override fun deviceProvisioningSuccess() = done(ProvResult.Ok)
                    override fun onProvisioningFailed(e: Exception?) = done(ProvResult.Failed)
                })
            }
        } ?: ProvResult.Failed
    }

    override suspend fun readDeviceKey(): String? {
        val d = device ?: return null
        val raw = withTimeoutOrNull(SESSION_TIMEOUT_MS) {
            suspendCancellableCoroutine<ByteArray?> { c ->
                d.sendDataToCustomEndPoint(DEVICE_KEY_ENDPOINT, DEVICE_KEY_REQUEST,object : ResponseListener {
                    override fun onSuccess(data: ByteArray?) { if (c.isActive) c.resume(data) }
                    override fun onFailure(e: Exception?) { if (c.isActive) c.resume(null) }
                })
            }
        } ?: return null
        val s = raw.toString(Charsets.UTF_8).trim().lowercase()
        return s.takeIf { KEY_RE.matches(it) }
    }

    override fun leaveHotspot() {
        runCatching { device?.disconnectDevice() }
        device = null
        runCatching {
            (ctx.getSystemService(Context.CONNECTIVITY_SERVICE) as ConnectivityManager).bindProcessToNetwork(null)
        }
    }

    private companion object {
        const val SCAN_TIMEOUT_MS = 15_000L
        const val JOIN_TIMEOUT_MS = 30_000L
        const val SESSION_TIMEOUT_MS = 10_000L
        const val PROVISION_TIMEOUT_MS = 60_000L
    }
}

