package com.albumdisplay.app.settings

import androidx.lifecycle.ViewModel
import com.albumdisplay.app.api.ApiResult
import com.albumdisplay.app.api.ClockSettings
import com.albumdisplay.app.api.DisplayApi
import com.albumdisplay.app.data.DisplayRepository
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

/** The clock brightness slider's range. The lower bound may be raised once the display's dimmest usable level is known. */
const val CLOCK_BRIGHTNESS_MIN = 1
const val CLOCK_BRIGHTNESS_MAX = 100

/** face is the wire name. error is shown inside the card. */
data class ClockUi(
    val enabled: Boolean,
    val face: String,
    val brightness: Int,
    val hour24: Boolean,
    val error: String? = null,
)

/**
 * The Clock card's logic. Every change is a read-modify-write of the display's settings that touches only its own
 * field of `clock`; changes are applied one at a time, in the order made. Not thread-safe by design: [dispatcher]
 * must be single-threaded (Main.immediate in the app). [clock] drives only the slider throttle.
 */
class ClockViewModel(
    private val apiProvider: suspend () -> DisplayApi?,
    dispatcher: CoroutineDispatcher = Dispatchers.Main.immediate,
    private val clock: () -> Long = System::currentTimeMillis,
    private val throttleMs: Long = 150,
) : ViewModel() {

    constructor(repo: DisplayRepository) : this({ repo.api() })

    private val scope = CoroutineScope(SupervisorJob() + dispatcher)
    private val _ui = MutableStateFlow<ClockUi?>(null)

    /** null until read, and when the display's settings have no clock (older display firmware): no card. */
    val ui: StateFlow<ClockUi?> = _ui.asStateFlow()

    /** Serialises every request sequence; the lock is fair, so changes go out in the order they were made. */
    private val saveLock = Mutex()

    /** The clock settings as last read from the display or saved to it. */
    private var lastSaved: ClockSettings? = null

    // Brightness: one sender coroutine keeps at most one save in flight and always sends the newest value.
    // (The same design as HomeViewModel's slider; it is not shared because that would mean refactoring that class.)
    private var pendingBrightness: Int? = null
    private var dragging = false
    private var released = false
    private var sending = false
    private var lastSendAt = Long.MIN_VALUE / 2
    private var sender: Job? = null

    /** Reads the display's clock settings. Sends a request, so the screen calls it, not init. */
    fun refresh(): Job =
        scope.launch {
            saveLock.withLock {
                val api = try { apiProvider() } catch (e: CancellationException) { throw e } catch (_: Exception) { null }
                    ?: return@withLock
                val g = try { api.getSettings() } catch (e: CancellationException) { throw e } catch (_: Exception) { null }
                if (g !is ApiResult.Ok) return@withLock
                val c = g.value.clock
                lastSaved = c
                _ui.update { old ->
                    if (c == null) null else ClockUi(
                        enabled = c.enabled,
                        face = c.face,
                        brightness = if (brightnessBusy() && old != null) old.brightness else c.brightness,
                        hour24 = c.hour24,
                        error = old?.error,
                    )
                }
            }
        }

    fun setEnabled(on: Boolean): Job {
        _ui.update { it?.copy(enabled = on) }
        return save({ it.copy(enabled = on) }) { ui, saved -> ui.copy(enabled = saved.enabled) }
    }

    fun setFace(face: String): Job {
        _ui.update { it?.copy(face = face) }
        return save({ it.copy(face = face) }) { ui, saved -> ui.copy(face = saved.face) }
    }

    fun setHour24(on: Boolean): Job {
        _ui.update { it?.copy(hour24 = on) }
        return save({ it.copy(hour24 = on) }) { ui, saved -> ui.copy(hour24 = saved.hour24) }
    }

    fun onBrightnessDrag(v: Int) {
        if (_ui.value == null) return
        val value = v.coerceIn(CLOCK_BRIGHTNESS_MIN, CLOCK_BRIGHTNESS_MAX)
        dragging = true
        released = false
        pendingBrightness = value
        _ui.update { it?.copy(brightness = value) }
        kickSender()
    }

    fun onBrightnessRelease() {
        dragging = false
        released = true
        if (pendingBrightness != null) kickSender()
    }

    override fun onCleared() { scope.cancel() }

    private fun brightnessBusy() = dragging || pendingBrightness != null || sending

    private fun kickSender() {
        if (sender?.isActive == true) return
        sender = scope.launch {
            while (true) {
                if (!released) {
                    val wait = lastSendAt + throttleMs - clock()
                    if (wait > 0) delay(wait)
                }
                val v = pendingBrightness ?: break
                pendingBrightness = null
                sending = true
                lastSendAt = clock()
                try {
                    save({ it.copy(brightness = v) }) { ui, saved -> ui.copy(brightness = saved.brightness) }.join()
                } finally { sending = false }
            }
        }
    }

    /**
     * Reads the display's settings, changes only [change] of `clock`, writes them back, then asks for a preview. On
     * failure [revert] puts the control's own field back to the value last known saved. A display with no clock
     * (older firmware) gets nothing sent: the card goes away.
     */
    private fun save(change: (ClockSettings) -> ClockSettings, revert: (ClockUi, ClockSettings) -> ClockUi): Job =
        scope.launch {
            saveLock.withLock {
                if (_ui.value == null) return@withLock
                val ok = try { trySave(change) } catch (e: CancellationException) { throw e } catch (_: Exception) { false }
                if (ok == null) return@withLock
                if (ok) {
                    _ui.update { it?.copy(error = null) }
                } else {
                    _ui.update { ui ->
                        val saved = lastSaved
                        if (ui == null) null
                        else (if (saved != null) revert(ui, saved) else ui).copy(error = SettingsMessages.UNREACHABLE)
                    }
                }
            }
        }

    /** true: saved (and a preview asked for); false: failed; null: the display has no clock. */
    private suspend fun trySave(change: (ClockSettings) -> ClockSettings): Boolean? {
        val api = apiProvider() ?: return false
        val g = api.getSettings() as? ApiResult.Ok ?: return false
        val current = g.value.clock
        if (current == null) {
            lastSaved = null
            _ui.value = null
            return null
        }
        lastSaved = current
        val next = change(current)
        if (api.putSettings(g.value.copy(clock = next)) !is ApiResult.Ok) return false
        lastSaved = next
        api.clockPreview() // a refusal (busy, clock not set) is not an error for the owner
        return true
    }
}
