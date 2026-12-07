package com.albumdisplay.app.home

import androidx.lifecycle.ViewModel
import com.albumdisplay.app.api.ApiResult
import com.albumdisplay.app.api.DisplayApi
import com.albumdisplay.app.api.DisplayState
import com.albumdisplay.app.api.Settings
import com.albumdisplay.app.data.DisplayRepository
import com.albumdisplay.app.domain.statusText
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
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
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
    val updateAvailable: Boolean = false,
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
        updateAvailable: Boolean = this.updateAvailable,
    ) = HomeUi(
        loading, unreachable, status, on, brightness, coverPixels, coverTitle,
        needsRelink, overrideActive, spotify, lastError, updateAvailable,
    )

    private fun fields(): List<Any?> = listOf(
        loading, unreachable, status, on, brightness, coverTitle, needsRelink, overrideActive, spotify, lastError, updateAvailable,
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
) : ViewModel() {

    constructor(repo: DisplayRepository, updateAvailable: suspend () -> Boolean = { false }) :
        this({ repo.api()?.asHomeApi() }, updateAvailable = updateAvailable)

    private val scope = CoroutineScope(SupervisorJob() + dispatcher)
    private val _ui = MutableStateFlow(HomeUi())
    val ui: StateFlow<HomeUi> = _ui.asStateFlow()

    private var api: HomeApi? = null
    private val refreshLock = Mutex()
    private var pollJob: Job? = null
    private var updateJob: Job? = null
    private var coverId: String? = null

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
        pollJob = scope.launch {
            while (true) {
                refreshNow()
                delay(POLL_MS)
            }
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
    }

    fun refresh() { scope.launch { refreshNow() } }

    suspend fun refreshNow() = refreshLock.withLock {
        val a = currentApi()
        if (a == null) { markUnreachable(); return@withLock }
        when (val r = a.state()) {
            is ApiResult.Ok -> applyState(a, r.value)
            else -> markUnreachable()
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

    private fun markUnreachable() {
        api = null // look the display up again on the next attempt
        _ui.update { it.copy(loading = false, unreachable = true) }
    }

    private fun sendPower(mode: String) {
        scope.launch {
            val a = currentApi()
            if (a == null) { markUnreachable(); return@launch }
            if (a.power(mode) is ApiResult.Ok) refreshNow() else markUnreachable()
        }
    }

    private suspend fun applyState(a: HomeApi, s: DisplayState) {
        var pixels = _ui.value.coverPixels
        if (s.cover == null) {
            coverId = null
            pixels = null
        } else if (s.cover.id != coverId) {
            val c = a.cover()
            if (c is ApiResult.Ok) { pixels = c.value; coverId = s.cover.id }
        }
        val now = LocalTime.ofInstant(Instant.ofEpochMilli(clock()), ZoneId.systemDefault())
        _ui.update {
            it.copy(
                loading = false,
                unreachable = false,
                status = statusText(s.power, now),
                on = s.power.on,
                brightness = if (brightnessBusy()) it.brightness else s.brightness,
                coverPixels = pixels,
                coverTitle = s.cover?.title,
                needsRelink = s.spotify == "needs_relink" || s.spotify == "not_linked",
                overrideActive = s.power.reason == "manual_on" || s.power.reason == "manual_off",
                spotify = s.spotify,
                lastError = s.lastError,
            )
        }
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
                try { sendBrightness(v) } finally { sending = false }
            }
        }
    }

    /** Read-modify-write so a schedule edit made elsewhere is never reverted. */
    private suspend fun sendBrightness(v: Int) {
        val a = currentApi()
        if (a == null) { markUnreachable(); return }
        when (val g = a.getSettings()) {
            is ApiResult.Ok -> if (a.putSettings(g.value.copy(brightness = v)) is ApiResult.Unreachable) markUnreachable()
            is ApiResult.Unreachable -> markUnreachable()
            else -> Unit
        }
    }

    private companion object {
        const val POLL_MS = 5000L
        const val THROTTLE_MS = 150L
    }
}
