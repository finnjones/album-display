package com.albumdisplay.app.home

import androidx.lifecycle.ViewModel
import com.albumdisplay.app.api.ApiResult
import com.albumdisplay.app.api.DisplayApi
import com.albumdisplay.app.api.DisplayState
import com.albumdisplay.app.api.Settings
import com.albumdisplay.app.data.DeviceStore
import com.albumdisplay.app.data.DisplayRepository
import com.albumdisplay.app.data.SeenSignal
import com.albumdisplay.app.domain.SignalMessages
import com.albumdisplay.app.domain.bandLabel
import com.albumdisplay.app.domain.displayErrorText
import com.albumdisplay.app.domain.showWeakNotice
import com.albumdisplay.app.domain.statusText
import com.albumdisplay.app.domain.unreachableText
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineDispatcher
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withTimeoutOrNull
import java.time.Instant
import java.time.LocalTime
import java.time.ZoneId

/** The slice of [DisplayApi] the Home screen uses. A seam so tests can fake the display. */
interface HomeApi {
    suspend fun state(): ApiResult<DisplayState>
    suspend fun getSettings(): ApiResult<Settings>
    suspend fun putSettings(s: Settings): ApiResult<Unit>
    suspend fun power(mode: String): ApiResult<Unit>
    suspend fun cover(): ApiResult<IntArray?>
}

fun DisplayApi.asHomeApi(): HomeApi = object : HomeApi {
    override suspend fun state() = this@asHomeApi.state()
    override suspend fun getSettings() = this@asHomeApi.getSettings()
    override suspend fun putSettings(s: Settings) = this@asHomeApi.putSettings(s)
    override suspend fun power(mode: String) = this@asHomeApi.power(mode)
    override suspend fun cover() = this@asHomeApi.cover()
}

/** Holds an IntArray, so equality compares pixel content. */
class HomeUi(
    val loading: Boolean = true,
    val unreachable: Boolean = false,
    val status: String = "",
    val on: Boolean = false,
    val brightness: Int = 0,
    val coverPixels: IntArray? = null,
    val coverTitle: String? = null,
    val needsRelink: Boolean = false,
    val overrideActive: Boolean = false,
    val spotify: String = "",
    val lastError: String = "",
    /** What the Home screen says about lastError ("" when there is none). */
    val errorText: String = "",
    val updateAvailable: Boolean = false,
    val reconnecting: Boolean = false,
    /** The display's Wi-Fi band (good, fair, weak, very_weak) or "" when unknown. */
    val signal: String = "",
    val weakNotice: Boolean = false,
    val unreachableText: String = SignalMessages.UNREACHABLE,
) {
    fun copy(
        loading: Boolean = this.loading,
        unreachable: Boolean = this.unreachable,
        status: String = this.status,
        on: Boolean = this.on,
        brightness: Int = this.brightness,
        coverPixels: IntArray? = this.coverPixels,
        coverTitle: String? = this.coverTitle,
        needsRelink: Boolean = this.needsRelink,
        overrideActive: Boolean = this.overrideActive,
        spotify: String = this.spotify,
        lastError: String = this.lastError,
        errorText: String = this.errorText,
        updateAvailable: Boolean = this.updateAvailable,
        reconnecting: Boolean = this.reconnecting,
        signal: String = this.signal,
        weakNotice: Boolean = this.weakNotice,
        unreachableText: String = this.unreachableText,
    ) = HomeUi(
        loading, unreachable, status, on, brightness, coverPixels, coverTitle,
        needsRelink, overrideActive, spotify, lastError, errorText, updateAvailable,
        reconnecting, signal, weakNotice, unreachableText,
    )

    private fun fields(): List<Any?> = listOf(
        loading, unreachable, status, on, brightness, coverTitle, needsRelink, overrideActive, spotify, lastError, errorText,
        updateAvailable,
        reconnecting, signal, weakNotice, unreachableText,
    )

    override fun equals(other: Any?): Boolean =
        other is HomeUi && fields() == other.fields() && coverPixels.contentEquals(other.coverPixels)

    override fun hashCode(): Int = 31 * fields().hashCode() + (coverPixels?.contentHashCode() ?: 0)

    override fun toString(): String = "HomeUi(${fields()}, cover=${coverPixels?.size})"
}

/**
 * Not thread-safe by design: [dispatcher] must be single-threaded (Main.immediate in the app, a test
 * dispatcher in tests). [clock] returns milliseconds and drives only the brightness throttle and the status
 * clock; [delay] uses the dispatcher's own time.
 */
class HomeViewModel(
    private val apiProvider: suspend () -> HomeApi?,
    dispatcher: CoroutineDispatcher = Dispatchers.Main.immediate,
    private val clock: () -> Long = System::currentTimeMillis,
    /** Whether a newer app or display version exists. May take seconds; any failure counts as false. */
    private val updateAvailable: suspend () -> Boolean = { false },
    /** The last Wi-Fi band seen, kept across launches, for the wording of the error. */
    private val loadSignal: suspend () -> SeenSignal? = { null },
    private val saveSignal: suspend (SeenSignal) -> Unit = {},
    /**
     * One deadline for each action the owner starts (power, a brightness change), the display look-up included.
     * When it runs out the app stops sending the action and the error card shows. A request that had already
     * reached the display can still take effect; the next read shows the real state.
     */
    private val actionDeadlineMs: Long = ACTION_DEADLINE_MS,
) : ViewModel() {

    constructor(repo: DisplayRepository, store: DeviceStore, updateAvailable: suspend () -> Boolean = { false }) :
        this(
            { repo.api()?.asHomeApi() },
            updateAvailable = updateAvailable,
            loadSignal = { store.lastSignal.first() },
            saveSignal = store::saveSignal,
        )

    private val scope = CoroutineScope(SupervisorJob() + dispatcher)
    private val _ui = MutableStateFlow(HomeUi())
    val ui: StateFlow<HomeUi> = _ui.asStateFlow()

    private var api: HomeApi? = null
    private val refreshLock = Mutex()
    private var pollJob: Job? = null
    private var updateJob: Job? = null
    private var signalJob: Job? = null
    private var patienceJob: Job? = null
    private var remembered: SeenSignal? = null
    private var savedBand: String? = null
    private var savedAt = 0L
    private var coverId: String? = null

    // On / Off / schedule: the screen shows the tap at once. One sender keeps at most one POST in flight and always
    // sends the newest tap. wantedPower holds the screen on the tap until a read made after the POST agrees with it.
    private var wantedPower: String? = null
    private var pendingPower: String? = null
    private var powerSent = false // the newest tap has reached the display
    private var powerSender: Job? = null
    private var readPower: PowerShown? = null // as the display last reported it, to go back to when a tap fails

    // Brightness: one sender coroutine keeps at most one PUT in flight and always sends the newest value.
    private var pendingBrightness: Int? = null
    private var dragging = false
    private var released = false
    private var sending = false
    private var lastSendAt = Long.MIN_VALUE / 2
    private var sender: Job? = null

    /** Polls /state every 5 s until [stop]. Idempotent. */
    fun start() {
        if (pollJob?.isActive == true) return
        restartPatience()
        pollJob = scope.launch {
            while (true) {
                refreshNow()
                delay(POLL_MS)
            }
        }
        signalJob?.cancel()
        signalJob = scope.launch {
            val seen = try {
                loadSignal()
            } catch (e: CancellationException) {
                throw e
            } catch (_: Exception) {
                null
            }
            if (remembered == null) remembered = seen
        }
        // Its own coroutine: the look-up can take seconds and must never hold up the first state read.
        updateJob?.cancel()
        updateJob = scope.launch {
            val found = try {
                updateAvailable()
            } catch (e: CancellationException) {
                throw e
            } catch (_: Exception) {
                false
            }
            _ui.update { it.copy(updateAvailable = found) }
        }
    }

    fun stop() {
        pollJob?.cancel()
        pollJob = null
        updateJob?.cancel()
        updateJob = null
        signalJob?.cancel()
        signalJob = null
        patienceJob?.cancel()
        patienceJob = null
    }

    fun refresh() { scope.launch { refreshNow() } }

    suspend fun refreshNow() = refreshLock.withLock {
        val a = currentApi()
        if (a == null) { showError(); return@withLock }
        when (val r = a.state()) {
            is ApiResult.Ok -> applyState(a, r.value)
            else -> markReconnecting()
        }
    }

    fun setOn(on: Boolean) = sendPower(if (on) "on" else "off")

    fun useSchedule() = sendPower("auto")

    fun onBrightnessDrag(v: Int) {
        dragging = true
        released = false
        pendingBrightness = v
        _ui.update { it.copy(brightness = v) }
        kickSender()
    }

    fun onBrightnessRelease() {
        dragging = false
        released = true
        if (pendingBrightness != null) kickSender()
    }

    override fun onCleared() { scope.cancel() }

    private suspend fun currentApi(): HomeApi? = api ?: apiProvider().also { api = it }

    /** The error card at once: no saved display, or an action that failed. */
    private fun showError() {
        api = null // look the display up again on the next attempt
        _ui.update {
            it.copy(
                loading = false,
                unreachable = true,
                reconnecting = false,
                unreachableText = unreachableText(remembered, clock()),
            )
        }
    }

    /** A failed read: keep everything on screen and wait for the patience clock before the error. */
    private fun markReconnecting() {
        api = null // look the display up again on the next attempt
        _ui.update { if (it.unreachable) it else it.copy(reconnecting = true) }
    }

    /** Independent of any call in flight, so a slow look-up or a hung request cannot push the error past 20 s. */
    private fun restartPatience() {
        patienceJob?.cancel()
        patienceJob = scope.launch {
            delay(PATIENCE_MS)
            showError()
        }
    }

    private suspend fun remember(band: String) {
        val now = clock()
        if (band == savedBand && now - savedAt < SAVE_EVERY_MS) return
        savedBand = band
        savedAt = now
        remembered = SeenSignal(band, now)
        // Bookkeeping above is set before the write on purpose: a failing store is retried on the next band change
        // or after 10 minutes, not on every poll. A hint that cannot be saved must never stop the poll.
        try {
            saveSignal(SeenSignal(band, now))
        } catch (e: CancellationException) {
            throw e
        } catch (_: Exception) {
        }
    }

    /** The part of the screen a power tap changes. */
    private class PowerShown(val on: Boolean, val status: String, val overrideActive: Boolean)

    private fun HomeUi.with(p: PowerShown) = copy(on = p.on, status = p.status, overrideActive = p.overrideActive)

    /** What the screen shows for a tap the display has not confirmed; [on] is kept for "auto". */
    private fun shownFor(mode: String, on: Boolean) = when (mode) {
        "on" -> PowerShown(true, "Turning on…", true)
        "off" -> PowerShown(false, "Turning off…", true)
        else -> PowerShown(on, "Going back to the schedule…", false)
    }

    private fun agrees(s: DisplayState, mode: String) = when (mode) {
        "on" -> s.power.on
        "off" -> !s.power.on
        else -> !isOverride(s)
    }

    private fun isOverride(s: DisplayState) = s.power.reason == "manual_on" || s.power.reason == "manual_off"

    private fun sendPower(mode: String) {
        wantedPower = mode
        pendingPower = mode
        powerSent = false
        _ui.update { it.with(shownFor(mode, it.on)) }
        if (powerSender?.isActive == true) return
        powerSender = scope.launch {
            while (true) {
                val m = pendingPower ?: break
                pendingPower = null
                // null: the deadline ran out and the look-up or the request was cancelled.
                val sent = withTimeoutOrNull(actionDeadlineMs) {
                    val a = currentApi() ?: return@withTimeoutOrNull false
                    a.power(m) is ApiResult.Ok
                }
                if (pendingPower != null) continue // tapped again meanwhile: only the newest tap counts
                if (sent == true) {
                    powerSent = true
                    confirmPower()
                } else {
                    wantedPower = null
                    _ui.update { it.with(readPower ?: PowerShown(false, "", false)) }
                    showError()
                }
            }
        }
    }

    /**
     * Reads the display until it agrees with the tap: it may answer with its old state for a moment. After the last
     * read the screen shows what the display says. Ordinary reads, outside the action's deadline.
     */
    private suspend fun confirmPower() {
        for (i in 1..CONFIRM_READS) {
            if (i > 1) delay(CONFIRM_EVERY_MS)
            if (pendingPower != null) return
            if (i == CONFIRM_READS) wantedPower = null
            refreshNow()
            if (wantedPower == null) return
        }
    }

    private suspend fun applyState(a: HomeApi, s: DisplayState) {
        restartPatience()
        val band = s.wifi?.quality?.takeIf { bandLabel(it) != null } ?: ""
        var pixels = _ui.value.coverPixels
        if (s.cover == null) {
            coverId = null
            pixels = null
        } else if (s.cover.id != coverId) {
            val c = a.cover()
            if (c is ApiResult.Ok) { pixels = c.value; coverId = s.cover.id }
        }
        val now = LocalTime.ofInstant(Instant.ofEpochMilli(clock()), ZoneId.systemDefault())
        val read = PowerShown(s.power.on, statusText(s.power, now, s.clockShowing), isOverride(s))
        readPower = read
        if (powerSent && wantedPower?.let { agrees(s, it) } == true) wantedPower = null
        val shown = wantedPower?.let { shownFor(it, s.power.on) } ?: read
        _ui.update {
            it.copy(
                loading = false,
                unreachable = false,
                reconnecting = false,
                status = shown.status,
                on = shown.on,
                brightness = if (brightnessBusy()) it.brightness else s.brightness,
                coverPixels = pixels,
                coverTitle = s.cover?.title,
                needsRelink = s.spotify == "needs_relink" || s.spotify == "not_linked",
                overrideActive = shown.overrideActive,
                spotify = s.spotify,
                lastError = s.lastError,
                errorText = if (s.lastError.isEmpty()) "" else
                    displayErrorText(s.lastError, s.spotifyLimit, clock(), ZoneId.systemDefault()),
                signal = band,
                weakNotice = showWeakNotice(band, s.lastError),
            )
        }
        if (band.isNotEmpty()) remember(band)
    }

    private fun brightnessBusy() = dragging || pendingBrightness != null || sending

    private fun kickSender() {
        if (sender?.isActive == true) return
        sender = scope.launch {
            while (true) {
                if (!released) {
                    val wait = lastSendAt + THROTTLE_MS - clock()
                    if (wait > 0) delay(wait)
                }
                val v = pendingBrightness ?: break
                pendingBrightness = null
                sending = true
                lastSendAt = clock()
                // An abandoned send still clears `sending` (finally), so the slider is never left locked.
                try {
                    if (withTimeoutOrNull(actionDeadlineMs) { sendBrightness(v) } == null) showError()
                } finally { sending = false }
            }
        }
    }

    /** Read-modify-write so a schedule edit made elsewhere is never reverted. */
    private suspend fun sendBrightness(v: Int) {
        val a = currentApi()
        if (a == null) { showError(); return }
        when (val g = a.getSettings()) {
            is ApiResult.Ok -> if (a.putSettings(g.value.copy(brightness = v)) is ApiResult.Unreachable) showError()
            is ApiResult.Unreachable -> showError()
            else -> Unit
        }
    }

    private companion object {
        const val POLL_MS = 5000L
        const val THROTTLE_MS = 150L
        const val PATIENCE_MS = 20_000L
        const val ACTION_DEADLINE_MS = 20_000L
        const val CONFIRM_READS = 5
        const val CONFIRM_EVERY_MS = 250L
        const val SAVE_EVERY_MS = 600_000L
    }
}
