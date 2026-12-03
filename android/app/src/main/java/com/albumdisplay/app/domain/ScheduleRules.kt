package com.albumdisplay.app.domain

import com.albumdisplay.app.api.Schedule
import com.albumdisplay.app.api.SchedulePair
import java.time.LocalTime

private val NOON = LocalTime.NOON

/** Minutes since noon, wrapping: rel(t) = t >= 12:00 ? t - 12h : t + 12h. */
private fun rel(t: LocalTime): Int {
    val m = t.hour * 60 + t.minute
    return if (t >= NOON) m - 720 else m + 720
}

/** Mirrors the firmware: the off time must fall before the on time inside a noon-to-noon window. */
fun pairValid(off: LocalTime, on: LocalTime): Boolean = rel(off) < rel(on)

fun defaultSchedule(): Schedule = Schedule(true, SchedulePair("22:30", "07:00"), null)
