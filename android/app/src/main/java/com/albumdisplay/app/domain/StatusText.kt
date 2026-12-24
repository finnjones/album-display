package com.albumdisplay.app.domain

import com.albumdisplay.app.api.PowerState
import java.time.LocalTime
import java.time.format.DateTimeFormatter
import java.time.temporal.ChronoUnit

private val HHMM = DateTimeFormatter.ofPattern("HH:mm")

/** With [clockShowing] (the clock is on the panel: the display is off, or nothing is playing) it says so. */
fun statusText(power: PowerState, now: LocalTime, clockShowing: Boolean = false): String {
    val base = baseStatusText(power, now)
    return if (clockShowing) "$base, showing the clock" else base
}

private fun baseStatusText(power: PowerState, now: LocalTime): String {
    val state = if (power.on) "On" else "Off"
    val until = power.nextChange?.let { " until $it" } ?: ""
    return when (power.reason) {
        "schedule", "manual_off" -> state + until
        "manual_on" ->
            if (power.manualOnRemainingS > 0) {
                val end = now.plusSeconds(power.manualOnRemainingS.toLong()).truncatedTo(ChronoUnit.MINUTES)
                "On for now, until ${end.format(HHMM)}"
            } else "On for now"
        "clock_not_synced" -> "Off until the display knows the time"
        "schedule_disabled" -> "$state (schedule off)"
        else -> state
    }
}
