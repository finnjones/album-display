package com.albumdisplay.app.settings

import android.content.Intent
import androidx.lifecycle.ViewModel
import com.albumdisplay.app.api.ApiResult
import com.albumdisplay.app.api.DisplayApi
import com.albumdisplay.app.api.Info
import com.albumdisplay.app.data.DeviceStore
import com.albumdisplay.app.data.DisplayRepository
import com.albumdisplay.app.data.LinkOutcome
import com.albumdisplay.app.data.awaitLinked
import com.albumdisplay.app.data.linkDisplay
import com.albumdisplay.app.domain.HealthLine
import com.albumdisplay.app.domain.healthLines
import com.albumdisplay.app.setup.SetupMessages
import com.albumdisplay.app.setup.SetupMode
import com.albumdisplay.app.spotify.SignInResult
import com.albumdisplay.app.spotify.SpotifyApps
import com.albumdisplay.app.spotify.SpotifySignIn
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineDispatcher
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharingStarted
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.receiveAsFlow
import kotlinx.coroutines.flow.stateIn
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch

object SettingsMessages {
    const val UNREACHABLE = "Couldn't reach the display. Check that it is on and on the same Wi-Fi."
    const val UNLINK_FAILED = "Couldn't unlink Spotify. Try again."
    const val RESET_FAILED = "Couldn't reset the display. Try again."
    const val LINKED = "Spotify linked."
    const val UNLINKED = "Spotify unlinked."
}

/** [spotify] is the display's own status (not_linked, linked, needs_relink) or "" until known. */
data class SettingsUi(
    val spotify: String = "",
    val busy: Boolean = false,
    val error: String? = null,
    val notice: String? = null,
)

/** One-shot navigation requests; the screen turns them into routes. */
sealed interface SettingsEvent {
    /** Change Wi-Fi: the setup flow, Wi-Fi step only. */
    data class OpenSetup(val mode: SetupMode) : SettingsEvent
    /** The display was reset or forgotten: start over with full setup. */
    data object DisplayGone : SettingsEvent
}

/** Not thread-safe by design: [dispatcher] must be single-threaded or serialised (Main.immediate in the app). */
class SettingsViewModel(
    private val apiProvider: suspend () -> DisplayApi?,
    private val store: DeviceStore,
    private val signIn: SpotifySignIn,
    dispatcher: CoroutineDispatcher = Dispatchers.Main.immediate,
    private val awaitLink: suspend (DisplayApi) -> LinkOutcome = { awaitLinked(it) },
    private val unlinkPollMs: Long = 1000,
) : ViewModel() {

    constructor(repo: DisplayRepository, store: DeviceStore, signIn: SpotifySignIn) :
        this({ repo.api() }, store, signIn)

    private val scope = CoroutineScope(SupervisorJob() + dispatcher)
    private val _info = MutableStateFlow<Info?>(null)
    val info: StateFlow<Info?> = _info.asStateFlow()
    private val _health = MutableStateFlow<List<HealthLine>>(emptyList())
    val health: StateFlow<List<HealthLine>> = _health.asStateFlow()

    /** The developer switch, as saved on this phone. The [health] lines are fetched and shown only while it is on. */
    val developer: StateFlow<Boolean> = store.developer.stateIn(scope, SharingStarted.Eagerly, false)
    private val accessGranted = MutableStateFlow(false)
    private val batteryOptimised = MutableStateFlow(false)

    /** The Phone link card: the saved switch, the last send, and what the system says about access and battery. */
    val phoneLink: StateFlow<PhoneLinkUi> = combine(
        store.phoneLinkOn, store.phoneLinkLastSentMs, accessGranted, batteryOptimised,
    ) { on, sent, access, battery ->
        val status = when {
            !on -> PhoneLinkStatus.Off
            !access -> PhoneLinkStatus.NeedsAccess
            else -> PhoneLinkStatus.Working(sent)
        }
        PhoneLinkUi(status, battery)
    }.stateIn(scope, SharingStarted.Eagerly, PhoneLinkUi(PhoneLinkStatus.Off, false))

    /** The screen reads these from the system each time it resumes: they change in system settings, not here. */
    fun setSystemChecks(accessGranted: Boolean, batteryOptimised: Boolean) {
        this.accessGranted.value = accessGranted
        this.batteryOptimised.value = batteryOptimised
    }

    /** Saves the phone link switch; the listener service follows the saved value. */
    fun setPhoneLink(on: Boolean): Job =
        scope.launch {
            try {
                store.savePhoneLink(on)
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) {
                _ui.update { it.copy(error = SetupMessages.UNEXPECTED) }
            }
        }

    private val _ui = MutableStateFlow(SettingsUi())
    val ui: StateFlow<SettingsUi> = _ui.asStateFlow()
    private val _events = Channel<SettingsEvent>(Channel.BUFFERED)
    val events: Flow<SettingsEvent> = _events.receiveAsFlow()

    /**
     * Reads the display name, firmware version and Spotify status, and the health lines while the developer switch
     * is on. Sends requests, so the screen calls it, not init.
     */
    fun refresh(): Job =
        scope.launch {
            val api = apiProvider() ?: return@launch
            (api.info() as? ApiResult.Ok)?.let { _info.value = it.value }
            (api.state() as? ApiResult.Ok)?.let { s ->
                _ui.update { it.copy(spotify = s.value.spotify) }
                if (!store.developer.first()) return@launch
                // An older display reports no wifi object and has no history route: ask nothing.
                val history = if (s.value.wifi != null) (api.wifiHistory() as? ApiResult.Ok)?.value else null
                _health.value = healthLines(s.value, history)
            }
        }

    /** Saves the developer switch; turning it on reads the lines at once. [developer] follows the saved value. */
    fun setDeveloper(on: Boolean): Job =
        scope.launch {
            try {
                store.saveDeveloper(on)
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) {
                _ui.update { it.copy(error = SetupMessages.UNEXPECTED) }
                return@launch
            }
            if (on) refresh().join()
        }

    /** The user's own Spotify developer app, as remembered on this phone; "" for the built-in one. */
    val ownClientId: StateFlow<String> = store.spotifyClientId.stateIn(scope, SharingStarted.Eagerly, "")

    private val _ownAppOpen = MutableStateFlow(false)

    /** Whether the guide to using an own Spotify app is showing. It closes by itself once the display is linked. */
    val ownAppOpen: StateFlow<Boolean> = _ownAppOpen.asStateFlow()

    fun openOwnApp() {
        _ui.update { it.copy(error = null, notice = null) }
        _ownAppOpen.value = true
    }

    /** Does nothing while linking: the display already has the request, so leaving would not stop it. */
    fun closeOwnApp() { if (!_ui.value.busy) _ownAppOpen.value = false }

    /**
     * The Spotify browser intent for [onSignInResult], through [clientId] or else the remembered developer app. Reads
     * the store itself: Home's "Link Spotify" asks before [ownClientId] has its first value.
     */
    suspend fun signInIntent(clientId: String? = null): Intent =
        signIn.intent(clientId ?: store.spotifyClientId.first().ifEmpty { SpotifyApps.builtIn })

    /**
     * [result] is the Intent from the browser round trip (null when the user backed out). Same contract as setup's
     * sign-in step; the refresh token lives only in this call and the request body, never in any state.
     */
    fun onSignInResult(result: Intent?) {
        if (_ui.value.busy) return
        _ui.value = SettingsUi(spotify = _ui.value.spotify, busy = true)
        launchBusy {
            when (val r = signIn.finish(result)) {
                is SignInResult.Ok -> {
                    val api = apiProvider()
                    if (api == null) return@launchBusy fail(SettingsMessages.UNREACHABLE)
                    if (linkDisplay(api, r) !is ApiResult.Ok) return@launchBusy fail(SetupMessages.LINK_UNREACHABLE)
                    val outcome = awaitLink(api)
                    if (outcome.mayBeLinked) store.saveSpotifyClientId(SpotifyApps.toRemember(r.clientId))
                    if (outcome == LinkOutcome.Linked) {
                        _ownAppOpen.value = false
                        _ui.value = SettingsUi(spotify = "linked", notice = SettingsMessages.LINKED)
                    } else {
                        fail(SetupMessages.LINK_FAILED)
                    }
                }
                is SignInResult.Cancelled, is SignInResult.Failed -> fail(SetupMessages.SIGNIN_DIDNT_FINISH)
            }
        }
    }

    /** DELETE /spotify; the display applies it a moment later, so poll /state a few times for the new status. */
    fun unlinkSpotify() {
        if (_ui.value.busy) return
        _ui.value = SettingsUi(spotify = _ui.value.spotify, busy = true)
        launchBusy {
            val api = apiProvider()
            if (api == null || api.unlinkSpotify() !is ApiResult.Ok) return@launchBusy fail(SettingsMessages.UNLINK_FAILED)
            var status = _ui.value.spotify
            var polls = 0
            do {
                delay(unlinkPollMs)
                (api.state() as? ApiResult.Ok)?.let { status = it.value.spotify }
                polls++
            } while (status == "linked" && polls < UNLINK_POLLS)
            _ui.value = SettingsUi(spotify = status, notice = SettingsMessages.UNLINKED)
        }
    }

    fun changeWifi() { _events.trySend(SettingsEvent.OpenSetup(SetupMode.WifiOnly)) }

    /** POST /reset; only after the display accepts it is the saved display forgotten. */
    fun resetDisplay() {
        if (_ui.value.busy) return
        _ui.value = SettingsUi(spotify = _ui.value.spotify, busy = true)
        launchBusy {
            val api = apiProvider()
            if (api == null || api.reset() !is ApiResult.Ok) return@launchBusy fail(SettingsMessages.RESET_FAILED)
            store.clear()
            _events.send(SettingsEvent.DisplayGone)
        }
    }

    /** Only drops the saved display on this phone; the display itself is not contacted. */
    fun forgetDisplay() {
        scope.launch {
            store.clear()
            _events.send(SettingsEvent.DisplayGone)
        }
    }

    private fun launchBusy(block: suspend () -> Unit) {
        scope.launch {
            try {
                block()
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) {
                fail(SetupMessages.UNEXPECTED)
            }
        }
    }

    private fun fail(message: String) {
        _ui.update { it.copy(busy = false, error = message, notice = null) }
    }

    override fun onCleared() {
        scope.cancel()
        super.onCleared()
    }

    private companion object { const val UNLINK_POLLS = 5 }
}
