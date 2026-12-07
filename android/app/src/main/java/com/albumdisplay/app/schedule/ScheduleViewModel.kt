package com.albumdisplay.app.schedule

import androidx.lifecycle.ViewModel
import com.albumdisplay.app.api.ApiResult
import com.albumdisplay.app.api.DisplayApi
import com.albumdisplay.app.api.Schedule
import com.albumdisplay.app.api.SchedulePair
import com.albumdisplay.app.api.Settings
import com.albumdisplay.app.data.DisplayRepository
import com.albumdisplay.app.domain.defaultSchedule
import com.albumdisplay.app.domain.pairValid
import com.albumdisplay.app.time.posixTzFor
import kotlinx.coroutines.CoroutineDispatcher
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import java.time.LocalTime
import java.time.ZoneId

object ScheduleMessages {
    const val INVALID_PAIR = "The off time must come before the on time, overnight."
    const val LOAD_FAILED = "Couldn't read the schedule from the display."
    const val SAVE_FAILED = "Couldn't save the schedule to the display. Try again."
}

/**
 * [weekend] null means weekends follow the everyday times. [loaded] is false until the display's schedule
 * has been read; [saved] turns true after a successful save.
 */
data class ScheduleUi(
    val enabled: Boolean = true,
    val everyday: SchedulePair = defaultSchedule().everyday,
    val weekend: SchedulePair? = null,
    val tzLabel: String = "",
    val error: String? = null,
    val loaded: Boolean = false,
    val busy: Boolean = true,
    val saved: Boolean = false,
)

/** Not thread-safe by design: [dispatcher] must be single-threaded or serialised (Main.immediate in the app). */
class ScheduleViewModel(
    private val apiProvider: suspend () -> DisplayApi?,
    dispatcher: CoroutineDispatcher = Dispatchers.Main.immediate,
    private val zone: () -> ZoneId = { ZoneId.systemDefault() },
) : ViewModel() {

    constructor(repo: DisplayRepository) : this({ repo.api() })

    private val scope = CoroutineScope(SupervisorJob() + dispatcher)
    private val _ui = MutableStateFlow(ScheduleUi(tzLabel = zone().id))
    val ui: StateFlow<ScheduleUi> = _ui.asStateFlow()
    private var job: Job? = null

    init { load() }

    /** Reads the schedule from the display. Also the retry after a failed load. */
    fun load() {
        job?.cancel()
        _ui.update { it.copy(busy = true, error = null) }
        job = scope.launch {
            val r = apiProvider()?.getSettings()
            if (r is ApiResult.Ok) {
                val s = r.value.schedule
                _ui.update { it.copy(enabled = s.enabled, everyday = s.everyday, weekend = s.weekend, loaded = true, busy = false) }
            } else {
                _ui.update { it.copy(error = ScheduleMessages.LOAD_FAILED, busy = false) }
            }
        }
    }

    fun setEnabled(enabled: Boolean) = edit { it.copy(enabled = enabled) }

    fun setEveryday(off: LocalTime, on: LocalTime) = edit { it.copy(everyday = pair(off, on)) }

    /** null turns the separate weekend schedule off. */
    fun setWeekend(pair: Pair<LocalTime, LocalTime>?) = edit { it.copy(weekend = pair?.let { (off, on) -> pair(off, on) }) }

    private fun edit(f: (ScheduleUi) -> ScheduleUi) = _ui.update { f(it).copy(error = null, saved = false) }

    /**
     * Read-modify-write: the display's current brightness is read just before the PUT, so a brightness
     * change made on Home is never reverted. Always sends the phone's time zone.
     */
    fun save() {
        val cur = _ui.value
        if (!cur.loaded || cur.busy) return
        if (!valid(cur.everyday) || cur.weekend?.let { !valid(it) } == true) {
            _ui.update { it.copy(error = ScheduleMessages.INVALID_PAIR) }
            return
        }
        _ui.update { it.copy(busy = true, error = null, saved = false) }
        job = scope.launch {
            val api = apiProvider()
            val fresh = (api?.getSettings() as? ApiResult.Ok)?.value
            val ok = fresh != null &&
                api.putSettings(Settings(fresh.brightness, posixTzFor(zone()), Schedule(cur.enabled, cur.everyday, cur.weekend))) is ApiResult.Ok
            _ui.update { if (ok) it.copy(busy = false, saved = true) else it.copy(busy = false, error = ScheduleMessages.SAVE_FAILED) }
        }
    }

    override fun onCleared() {
        scope.cancel()
        super.onCleared()
    }

    private fun valid(p: SchedulePair) = pairValid(LocalTime.parse(p.off), LocalTime.parse(p.on))

    private fun pair(off: LocalTime, on: LocalTime) = SchedulePair(hhmm(off), hhmm(on))

    private fun hhmm(t: LocalTime) = "${t.hour.toString().padStart(2, '0')}:${t.minute.toString().padStart(2, '0')}"
}
