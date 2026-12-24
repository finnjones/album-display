package com.albumdisplay.app.settings

import androidx.lifecycle.ViewModel
import com.albumdisplay.app.api.ApiResult
import com.albumdisplay.app.api.ClockSettings
import com.albumdisplay.app.api.DisplayApi
import com.albumdisplay.app.api.IdleClock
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

/** The waits offered for the clock when nothing is playing, in minutes. */
val IDLE_MINUTES = listOf(1, 5, 15, 30)

/** face is the wire name. error is shown inside the card. idle is null with display firmware that does not have it. */
data class ClockUi(
    val enabled: Boolean,
    val face: String,
    val brightness: Int,
    val hour24: Boolean,
    val error: String? = null,
    val idle: IdleClock? = null,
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

    private enum class Field { ENABLED, FACE, HOUR24, BRIGHTNESS, IDLE_ENABLED, IDLE_MINUTES }

    /** Changes to each non-slider field that are queued or in flight (the slider has its own pending state). */
    private val queued = IntArray(Field.entries.size)

    /** True while the owner's newest choice for [f] has not been settled with the display; the control must not be overwritten. */
    private fun busy(f: Field) = if (f == Field.BRIGHTNESS) brightnessBusy() else queued[f.ordinal] > 0

    /** [this] with the one field [f] taken from [c]. */
    private fun ClockUi.with(f: Field, c: ClockSettings) = when (f) {
        Field.ENABLED -> copy(enabled = c.enabled)
        Field.FACE -> copy(face = c.face)
        Field.HOUR24 -> copy(hour24 = c.hour24)
        Field.BRIGHTNESS -> copy(brightness = c.brightness)
        // a display without it (older firmware) has no such control
        Field.IDLE_ENABLED -> copy(idle = c.idle?.let { idle?.copy(enabled = it.enabled) })
        Field.IDLE_MINUTES -> copy(idle = c.idle?.let { idle?.copy(minutes = it.minutes) })
    }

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
                    if (c == null) null else {
                        var u = ClockUi(c.enabled, c.face, c.brightness, c.hour24, old?.error, c.idle)
                        // a field with a change queued or in flight keeps the owner's choice
                        if (old != null) {
                            val chosen = ClockSettings(old.enabled, old.brightness, old.face, old.hour24, old.idle)
                            for (f in Field.entries) if (busy(f)) u = u.with(f, chosen)
                        }
                        u
                    }
                }
            }
        }

    fun setEnabled(on: Boolean): Job {
        _ui.update { it?.copy(enabled = on) }
        return save(Field.ENABLED) { it.copy(enabled = on) }
    }

    fun setFace(face: String): Job {
        _ui.update { it?.copy(face = face) }
        return save(Field.FACE) { it.copy(face = face) }
    }

    fun setHour24(on: Boolean): Job {
        _ui.update { it?.copy(hour24 = on) }
        return save(Field.HOUR24) { it.copy(hour24 = on) }
    }

    fun setIdleEnabled(on: Boolean): Job {
        _ui.update { it?.copy(idle = it.idle?.copy(enabled = on)) }
        return save(Field.IDLE_ENABLED) { it.copy(idle = it.idle?.copy(enabled = on)) }
    }

    fun setIdleMinutes(minutes: Int): Job {
        _ui.update { it?.copy(idle = it.idle?.copy(minutes = minutes)) }
        return save(Field.IDLE_MINUTES) { it.copy(idle = it.idle?.copy(minutes = minutes)) }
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
        else if (!sending) lastSaved?.let { saved -> _ui.update { it?.with(Field.BRIGHTNESS, saved) } } // nothing left to send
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
                    save(Field.BRIGHTNESS) { it.copy(brightness = v) }.join()
                } finally { sending = false }
            }
        }
    }

    /**
     * Reads the display's settings, changes only [field] of `clock`, writes them back, then asks for a preview (not when the
     * change switches the clock off, nor for the clock when nothing is playing: a preview has the night brightness). While a
     * newer change to the same field is queued the control is left alone; when the last one finishes the control shows
     * what the display has (the saved value, or the last known saved value on failure, with the message). A display
     * with no clock (older firmware) gets nothing sent: the card goes away.
     */
    private fun save(field: Field, change: (ClockSettings) -> ClockSettings): Job {
        if (field != Field.BRIGHTNESS) queued[field.ordinal]++
        return scope.launch {
            try {
                saveLock.withLock {
                    if (_ui.value == null) return@withLock
                    val ok = try { trySave(change, preview = field != Field.IDLE_ENABLED && field != Field.IDLE_MINUTES) } catch (e: CancellationException) { throw e } catch (_: Exception) { false }
                        ?: return@withLock
                    val newer = if (field == Field.BRIGHTNESS) dragging || pendingBrightness != null else queued[field.ordinal] > 1
                    val saved = lastSaved
                    _ui.update { ui ->
                        if (ui == null) null
                        else (if (!newer && saved != null) ui.with(field, saved) else ui)
                            .copy(error = if (ok) null else SettingsMessages.UNREACHABLE)
                    }
                }
            } finally {
                if (field != Field.BRIGHTNESS) queued[field.ordinal]--
            }
        }
    }

    /** true: saved (and, with [preview], a preview asked for, unless the clock was switched off); false: failed; null: the display has no clock. */
    private suspend fun trySave(change: (ClockSettings) -> ClockSettings, preview: Boolean): Boolean? {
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
        // Switching the clock off must not show it: no preview then. A refusal (busy, clock not set) is not an error for the owner.
        if (preview && !(current.enabled && !next.enabled)) api.clockPreview()
        return true
    }
}
