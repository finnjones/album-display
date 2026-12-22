package com.albumdisplay.app.setup

import android.content.Intent
import androidx.lifecycle.ViewModel
import androidx.lifecycle.viewModelScope
import com.albumdisplay.app.api.ApiResult
import com.albumdisplay.app.api.DisplayApi
import com.albumdisplay.app.api.Schedule
import com.albumdisplay.app.api.Settings
import com.albumdisplay.app.data.DeviceStore
import com.albumdisplay.app.data.DisplayFinder
import com.albumdisplay.app.data.FoundDisplay
import com.albumdisplay.app.data.LinkOutcome
import com.albumdisplay.app.data.SavedDisplay
import com.albumdisplay.app.data.awaitLinked
import com.albumdisplay.app.data.linkDisplay
import com.albumdisplay.app.domain.defaultSchedule
import com.albumdisplay.app.spotify.SignInResult
import com.albumdisplay.app.spotify.SpotifyApps
import com.albumdisplay.app.spotify.SpotifySignIn
import com.albumdisplay.app.time.posixTzFor
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.firstOrNull
import kotlinx.coroutines.launch
import kotlinx.coroutines.withTimeoutOrNull
import okhttp3.HttpUrl
import java.time.ZoneId

enum class SetupMode { Full, WifiOnly }

sealed interface SetupStep {
    /** Hotspot password and setup (proof-of-possession) code from the label. */
    data class EnterLabel(
        val error: String? = null,
        /** Show the optional "Display network name" field (after a failed scan or a bad typed name). */
        val showNameField: Boolean = false,
        /** Location toggle is off: offer a button that opens the location settings. */
        val locationOff: Boolean = false,
        /** Show the typed-codes fields (after "Type the codes instead", an unavailable scanner, or a failed name search). */
        val showTypedFields: Boolean = false,
    ) : SetupStep
    data object JoiningHotspot : SetupStep
    data class PickWifi(val networks: List<String>, val error: String? = null) : SetupStep
    data object SendingWifi : SetupStep
    /** [error] null means still searching. */
    data class FindingDisplay(val error: String? = null) : SetupStep
    /** [busy] while the token is handed over and the display confirms the link. */
    data class SignIn(val error: String? = null, val busy: Boolean = false) : SetupStep
    data class ScheduleConfirm(val schedule: Schedule, val error: String? = null, val busy: Boolean = false) : SetupStep
    data object Done : SetupStep
}

object SetupMessages {
    const val JOIN_REFUSED = "Couldn't join the display's network. Check the codes and try again."
    const val NO_HOTSPOT = "Couldn't find the display's network. Is the display showing its setup code, and close to the phone?"
    const val SCAN_JOIN_REFUSED = "Couldn't join the display's network. Scan the code again, or type the codes instead."
    const val SCAN_PERMISSION = "Allow nearby Wi-Fi access so the app can connect to the display."
    const val PERMISSION = "Allow location and nearby Wi-Fi access so the app can find the display's network."
    const val LOCATION_OFF = "Turn on Location in your phone's settings so the app can find the display's network."
    const val PREFIX_REQUIRED = "The display's network name starts with AlbumDisplay-."
    const val WRONG_POP = "That setup code didn't work."
    const val WRONG_WIFI_PASSWORD = "That Wi-Fi password didn't work. Try again."
    const val NETWORK_NOT_FOUND = "The display can't see that Wi-Fi network. Check the name and try again."
    const val WIFI_FAILED = "The display couldn't connect to that Wi-Fi. Try again."
    const val NO_KEY = "Couldn't finish setup with the display. Try again, and if it keeps happening, reset the display."
    const val NOT_FOUND = "The display joined Wi-Fi but this phone can't see it. Is the phone on the same network?"
    const val SIGNIN_DIDNT_FINISH = "Sign-in didn't finish."
    const val LINK_UNREACHABLE = "Couldn't reach the display to finish linking Spotify. Sign in again to retry."
    const val LINK_FAILED = "The display didn't link to Spotify. Sign in again to retry."
    const val LINK_KEY_REJECTED = "The display didn't accept this phone. Start setup again from the beginning."
    const val NO_NETWORKS = "Couldn't find any Wi-Fi networks. Type your network name instead."
    const val NOT_OUR_CODE = "That's not a display setup code. Scan the code on the display's screen."
    const val SCANNER_UNAVAILABLE = "Couldn't open the scanner. Type the codes instead."
    const val UNEXPECTED = "Something went wrong. Please try again."
    const val SCHEDULE_FAILED = "Couldn't save the schedule to the display. Try again."
}

/**
 * First-time setup (Full) and Change Wi-Fi (WifiOnly). Pure state machine: every Android specific is behind
 * [Provisioner], [DisplayFinder], [SpotifySignIn] and [DeviceStore]. The refresh token is never held in state.
 */
class SetupViewModel(
    private val mode: SetupMode,
    private val provisioner: Provisioner,
    private val finder: DisplayFinder,
    private val store: DeviceStore,
    private val signIn: SpotifySignIn,
    private val apiFactory: (HttpUrl, String?) -> DisplayApi,
    private val zone: () -> ZoneId = { ZoneId.systemDefault() },
    private val findTimeoutMs: Long = 30_000,
    private val scanTimeoutMs: Long = 15_000,
    private val awaitLink: suspend (DisplayApi) -> LinkOutcome = { awaitLinked(it) },
    scope: CoroutineScope? = null,
) : ViewModel() {
    private val scope: CoroutineScope = scope ?: viewModelScope
    val isWifiOnly: Boolean get() = mode == SetupMode.WifiOnly
    private val _step = MutableStateFlow<SetupStep>(SetupStep.EnterLabel())
    val step: StateFlow<SetupStep> = _step.asStateFlow()

    private var job: Job? = null
    private var networks: List<String> = emptyList()
    private var displayName: String = ""
    private var deviceKey: String? = null

    /**
     * The first join's hotspot password and setup code, held only so a failed Wi-Fi attempt can re-make the hotspot
     * connection. Private fields only (never in a step, a log or saved state); cleared by [clearJoinSecrets].
     */
    private var hotspotPassword: String? = null
    private var setupCode: String? = null

    /** The library drops the hotspot link after every failed Wi-Fi attempt, so the next one must rejoin first. */
    private var needsRejoin = false

    private fun clearJoinSecrets() {
        hotspotPassword = null
        setupCode = null
        needsRejoin = false
    }
    /** Once the name field has been shown (or a name submitted) it stays visible, so a typed value is never sent while hidden. */
    private var nameShown = false

    /** Once the typed fields have been opened they stay open. Showing the name field implies them. */
    private var typedShown = false

    /** The current attempt began with a scan, so failures get scan-specific wording. */
    private var viaScan = false

    private fun label(error: String? = null, locationOff: Boolean = false) =
        SetupStep.EnterLabel(error, showNameField = nameShown, locationOff = locationOff, showTypedFields = typedShown || nameShown)
    private var display: SavedDisplay? = null

    private fun run(block: suspend () -> Unit) {
        job?.cancel()
        job = scope.launch {
            try {
                block()
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) {
                failed()
            }
        }
    }

    init {
        // First-time setup only starts without a saved display. One that is there was found by this same setup before
        // Android closed the app, which a long visit to Spotify's site makes likely: go on at the sign-in.
        if (mode == SetupMode.Full) this.scope.launch {
            val d = store.saved.first() ?: return@launch
            if (_step.value != SetupStep.EnterLabel()) return@launch
            displayName = d.name
            deviceKey = d.deviceKey
            display = d
            _step.value = SetupStep.SignIn()
        }
    }

    /** An unexpected exception (e.g. SecurityException): never leave the hotspot bound; stay on a step with a plain message. */
    private fun failed() {
        val msg = SetupMessages.UNEXPECTED
        when (val s = _step.value) {
            is SetupStep.SignIn -> _step.value = SetupStep.SignIn(msg)
            is SetupStep.ScheduleConfirm -> _step.value = s.copy(error = msg, busy = false)
            is SetupStep.FindingDisplay -> _step.value = SetupStep.FindingDisplay(msg)
            else -> { _step.value = label(msg) }
        }
        if (_step.value is SetupStep.EnterLabel) { clearJoinSecrets(); provisioner.leaveHotspot() }
    }

    /** Runtime permission request was refused. */
    fun onPermissionDenied(fromScan: Boolean = false) {
        _step.value = label(if (fromScan) SetupMessages.SCAN_PERMISSION else SetupMessages.PERMISSION)
    }

    /** The Spotify browser intent for the SignIn step, through the built-in developer app or the user's own. */
    fun signInIntent(clientId: String = SpotifyApps.builtIn): Intent = signIn.intent(clientId)

    /** The user chose "Type the codes instead". */
    fun showTypedCodes() {
        val cur = _step.value as? SetupStep.EnterLabel ?: return
        typedShown = true
        _step.value = cur.copy(showTypedFields = true)
    }

    /** A scan finished. Ignored unless setup is still on the first step. The raw value is never logged or kept. */
    fun onScanned(result: ScanResult) {
        if (_step.value !is SetupStep.EnterLabel) return
        when (result) {
            ScanResult.Cancelled -> Unit
            ScanResult.Unavailable -> {
                typedShown = true
                _step.value = label(SetupMessages.SCANNER_UNAVAILABLE)
            }
            is ScanResult.Code -> {
                val codes = parseSetupQr(result.raw)
                if (codes == null) _step.value = label(SetupMessages.NOT_OUR_CODE)
                else {
                    submitLabel(codes.hotspotPassword, codes.setupCode, codes.networkName, fromScan = true)
                }
            }
        }
    }

    /** [typedName] is the optional manually typed hotspot name; when given, the scan is skipped. */
    fun submitLabel(hotspotPassword: String, pop: String, typedName: String = "", fromScan: Boolean = false) {
        if (_step.value !is SetupStep.EnterLabel) return
        viaScan = fromScan
        val typed = typedName.trim()
        if (typed.isNotEmpty()) nameShown = true
        if (typed.isNotEmpty() && (!typed.startsWith(HOTSPOT_PREFIX) || typed.length == HOTSPOT_PREFIX.length)) {
            _step.value = label(SetupMessages.PREFIX_REQUIRED)
            return
        }
        if (typed.isEmpty() && !provisioner.locationEnabled()) {
            _step.value = label(SetupMessages.LOCATION_OFF, locationOff = true)
            return
        }
        _step.value = SetupStep.JoiningHotspot
        run {
            val ssid = typed.ifEmpty {
                (withTimeoutOrNull(scanTimeoutMs) { provisioner.scanHotspots() } ?: emptyList()).firstOrNull { it.startsWith(HOTSPOT_PREFIX) }
            }
            if (ssid == null) {
                provisioner.leaveHotspot()
                nameShown = true
                _step.value = label(SetupMessages.NO_HOTSPOT)
                return@run
            }
            displayName = ssid
            this.hotspotPassword = hotspotPassword
            setupCode = pop.trim()
            needsRejoin = false
            if (!provisioner.joinHotspot(ssid, hotspotPassword)) return@run backToLabel(if (viaScan) SetupMessages.SCAN_JOIN_REFUSED else SetupMessages.JOIN_REFUSED)
            if (!provisioner.startSession(pop.trim())) return@run backToLabel(SetupMessages.WRONG_POP)
            // Read the key now, inside the secure session: once the display reports Wi-Fi connected the library
            // drops the session and the phone's hotspot link, so nothing can be read afterwards.
            deviceKey = provisioner.readDeviceKey() ?: provisioner.readDeviceKey()
            if (deviceKey == null && mode == SetupMode.Full) return@run backToLabel(SetupMessages.NO_KEY)
            networks = withTimeoutOrNull(scanTimeoutMs) { provisioner.scanNetworks() } ?: emptyList()
            _step.value = SetupStep.PickWifi(networks, if (networks.isEmpty()) SetupMessages.NO_NETWORKS else null)
        }
    }

    private fun backToLabel(error: String) {
        clearJoinSecrets()
        provisioner.leaveHotspot()
        _step.value = label(error)
    }

    fun chooseWifi(ssid: String, password: String) {
        if (_step.value !is SetupStep.PickWifi) return
        _step.value = SetupStep.SendingWifi
        run {
            if (needsRejoin) {
                val pw = hotspotPassword
                val pop = setupCode
                if (pw == null || pop == null) return@run backToLabel(SetupMessages.UNEXPECTED)
                if (!provisioner.joinHotspot(displayName, pw)) return@run backToLabel(if (viaScan) SetupMessages.SCAN_JOIN_REFUSED else SetupMessages.JOIN_REFUSED)
                if (!provisioner.startSession(pop)) return@run backToLabel(SetupMessages.WRONG_POP)
                needsRejoin = false
            }
            val result = provisioner.sendWifi(ssid, password)
            if (result != ProvResult.Ok) needsRejoin = true
            when (result) {
                ProvResult.WrongPassword -> _step.value = SetupStep.PickWifi(networks, SetupMessages.WRONG_WIFI_PASSWORD)
                ProvResult.NetworkNotFound -> _step.value = SetupStep.PickWifi(networks, SetupMessages.NETWORK_NOT_FOUND)
                ProvResult.Failed -> _step.value = SetupStep.PickWifi(networks, SetupMessages.WIFI_FAILED)
                ProvResult.Ok -> afterWifiAccepted()
            }
        }
    }

    /**
     * The display accepted the Wi-Fi, so the library has already dropped the session and the hotspot link: nothing
     * more can be read from the display. Uses the key read before Wi-Fi was sent (Change Wi-Fi falls back to the
     * saved display's key), then leaves the hotspot and looks for the display on the home network.
     */
    private suspend fun afterWifiAccepted() {
        val saved = if (mode == SetupMode.WifiOnly) store.saved.first() else null
        val key = deviceKey ?: saved?.deviceKey
        clearJoinSecrets()
        provisioner.leaveHotspot()
        if (key == null) return backToLabel(SetupMessages.NO_KEY)
        deviceKey = key
        findDisplay()
    }

    fun retryFind() {
        if ((_step.value as? SetupStep.FindingDisplay)?.error == null) return
        run { findDisplay() }
    }

    private suspend fun findDisplay() {
        _step.value = SetupStep.FindingDisplay()
        val key = deviceKey ?: return backToLabel(SetupMessages.NO_KEY)
        val found = locate(key)
        if (found == null) {
            _step.value = SetupStep.FindingDisplay(SetupMessages.NOT_FOUND)
            return
        }
        // A different key (display was reset) replaces the saved one; the same key just refreshes the host.
        val d = SavedDisplay(found.name, found.host, key)
        store.save(d)
        display = d
        _step.value = if (mode == SetupMode.WifiOnly) SetupStep.Done else SetupStep.SignIn()
    }

    /**
     * Looks the display up by name and keeps only an address where its API answers /info with that name.
     * Right after Wi-Fi succeeds the display still has its setup hotspot up for a few seconds and announces itself
     * there too (192.168.4.1, where port 80 is the setup server, not the API); that address must never be saved.
     */
    private suspend fun locate(key: String, budgetMs: Long = findTimeoutMs): FoundDisplay? = withTimeoutOrNull(budgetMs) {
        var f: FoundDisplay? = null
        while (f == null) {
            f = finder.find().firstOrNull { it.name == displayName && answersAs(it.host, key) }
            if (f == null) delay(1000)
        }
        f
    }

    private suspend fun answersAs(host: String, key: String): Boolean {
        val info = runCatching { apiFactory(DisplayApi.baseUrl(host), key).info() }.getOrNull()
        return info is ApiResult.Ok && info.value.name == displayName
    }

    /**
     * After a link request could not reach the saved address: find the display again so the next sign-in works.
     * One short lookup only (the user is watching a spinner); if it fails the next sign-in tries the saved address.
     */
    private suspend fun refreshAddress(d: SavedDisplay) {
        val found = locate(d.deviceKey, minOf(findTimeoutMs, REFRESH_BUDGET_MS)) ?: return
        if (found.host == d.host) return
        val moved = d.copy(host = found.host)
        store.save(moved)
        display = moved
    }

    /** [result] is the Intent from the browser round trip (null when the user backed out). */
    fun onSignInResult(result: Intent?) {
        val cur = _step.value as? SetupStep.SignIn ?: return
        if (cur.busy) return
        val d = display ?: return
        _step.value = SetupStep.SignIn(busy = true)
        run {
            when (val r = signIn.finish(result)) {
                is SignInResult.Ok -> {
                    val api = apiFactory(DisplayApi.baseUrl(d.host), d.deviceKey)
                    // r (the token) goes into the request and is dropped; a failed POST means signing in again.
                    when (linkDisplay(api, r)) {
                        is ApiResult.Ok -> Unit
                        ApiResult.Unauthorized -> {
                            _step.value = SetupStep.SignIn(SetupMessages.LINK_KEY_REJECTED)
                            return@run
                        }
                        ApiResult.Unreachable -> {
                            refreshAddress(d)
                            _step.value = SetupStep.SignIn(SetupMessages.LINK_UNREACHABLE)
                            return@run
                        }
                        else -> {
                            _step.value = SetupStep.SignIn(SetupMessages.LINK_FAILED)
                            return@run
                        }
                    }
                    val outcome = awaitLink(api)
                    if (outcome.mayBeLinked) store.saveSpotifyClientId(SpotifyApps.toRemember(r.clientId))
                    when (outcome) {
                        LinkOutcome.Linked -> _step.value = SetupStep.ScheduleConfirm(defaultSchedule())
                        else -> _step.value = SetupStep.SignIn(SetupMessages.LINK_FAILED)
                    }
                }
                is SignInResult.Cancelled, is SignInResult.Failed ->
                    _step.value = SetupStep.SignIn(SetupMessages.SIGNIN_DIDNT_FINISH)
            }
        }
    }

    /** Sends the schedule with the display's current brightness (60 if unreadable), its clock settings (none if unreadable) and the phone's time zone. */
    fun confirmSchedule() {
        val cur = _step.value as? SetupStep.ScheduleConfirm ?: return
        if (cur.busy) return
        val d = display ?: return
        _step.value = cur.copy(error = null, busy = true)
        run {
            val api = apiFactory(DisplayApi.baseUrl(d.host), d.deviceKey)
            val fetched = (api.getSettings() as? ApiResult.Ok)?.value
            val r = api.putSettings(
                Settings(fetched?.brightness ?: DEFAULT_BRIGHTNESS, posixTzFor(zone()), cur.schedule, fetched?.clock),
            )
            _step.value = if (r is ApiResult.Ok) SetupStep.Done else cur.copy(error = SetupMessages.SCHEDULE_FAILED, busy = false)
        }
    }

    /** Back out of the flow: closes any hotspot link. */
    fun cancel() {
        job?.cancel()
        clearJoinSecrets()
        provisioner.leaveHotspot()
        _step.value = label()
    }

    override fun onCleared() {
        clearJoinSecrets()
        provisioner.leaveHotspot()
        super.onCleared()
    }

    private companion object {
        const val DEFAULT_BRIGHTNESS = 60
        /** One discovery round (~5 s) plus the address check. */
        const val REFRESH_BUDGET_MS = 8_000L
    }
}
