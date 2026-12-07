package com.albumdisplay.app.time

import java.time.Instant
import java.time.Month
import java.time.ZoneId
import java.time.ZoneOffset
import java.time.zone.ZoneOffsetTransitionRule
import java.time.zone.ZoneOffsetTransitionRule.TimeDefinition
import java.time.zone.ZoneRules

/**
 * POSIX TZ string for [zone], in the forms newlib's `tzset()` on the display parses.
 *
 * - Zone with an exact yearly DST rule: `STD<std>DST<dst>,Mm.w.d[/h[:mm]],Mm.w.d[/h[:mm]]`
 *   (start rule first, then end rule; `/h` omitted when it is 2:00; `h` always 0..24).
 * - Otherwise: `STD<offset>`, the offset in force at [now].
 *
 * Names are always the literal `STD` and `DST` (newlib needs at least 3 letters; the firmware
 * ignores them). POSIX offsets are west-positive, so `+10:00` is written `-10`.
 *
 * [now] matters only when no DST rule is written: zones without transition rules, and zones
 * whose rules cannot be written exactly as `Mm.w.d/h` with `h` in 0..24 (e.g. America/Nuuk,
 * Asia/Jerusalem), which fall back to the current fixed offset.
 */
fun posixTzFor(zone: ZoneId, now: Instant = Instant.now()): String = posixTzFor(zone.rules, now)

internal fun posixTzFor(rules: ZoneRules, now: Instant): String =
    dstString(rules.transitionRules) ?: "STD" + posixOffset(rules.getOffset(now))

/** The DST form, or null when the rules cannot be written exactly. */
private fun dstString(rules: List<ZoneOffsetTransitionRule>): String? {
    if (rules.size != 2) return null
    // The transition that raises the offset starts DST. java.time's list order is not
    // start-then-end (southern-hemisphere zones list the April rule first).
    val start = rules.singleOrNull { it.offsetAfter.totalSeconds > it.offsetBefore.totalSeconds } ?: return null
    val end = rules.singleOrNull { it.offsetAfter.totalSeconds < it.offsetBefore.totalSeconds } ?: return null
    if (start.offsetAfter != end.offsetBefore || start.offsetBefore != end.offsetAfter) return null
    val startRule = mRule(start) ?: return null
    val endRule = mRule(end) ?: return null
    return "STD" + posixOffset(start.offsetBefore) + "DST" + posixOffset(start.offsetAfter) +
        ",$startRule,$endRule"
}

/**
 * `Mm.w.d[/h[:mm[:ss]]]` for [rule], with the time as wall-clock time in the offset in force
 * before the transition, written with `h` in 0..24 (POSIX and newlib accept `/24`).
 *
 * Each way of writing the time in 0..24h is tried, unshifted first: a time outside that range
 * moves the rule by whole days, and 00:00 may also be written as 24:00 on the previous day
 * (Santiago: 00:00 on Sunday>=2 is `/24` on Saturday>=1, i.e. `M9.1.6/24`). A shifted rule is
 * kept only when it is an exact `Mm.w.d`. Returns null when no form is exact.
 */
private fun mRule(rule: ZoneOffsetTransitionRule): String? {
    val dow = rule.dayOfWeek ?: return null // fixed-date rules have no Mm.w.d form
    val ruleSeconds = rule.localTime.toSecondOfDay() + if (rule.isMidnightEndOfDay) DAY else 0
    val seconds = ruleSeconds + when (rule.timeDefinition) {
        TimeDefinition.WALL -> 0
        TimeDefinition.STANDARD -> rule.offsetBefore.totalSeconds - rule.standardOffset.totalSeconds
        TimeDefinition.UTC -> rule.offsetBefore.totalSeconds
        null -> return null
    }
    // Day shifts k that put the time in 0..24h: one, or two when the time is a whole day
    // multiple (k with /0, or k - 1 with /24). Prefer the smallest shift.
    val k = Math.floorDiv(seconds, DAY)
    val shifts = if (Math.floorMod(seconds, DAY) == 0) listOf(k, k - 1) else listOf(k)
    for (shiftDays in shifts.sortedBy { Math.abs(it) }) {
        val time = seconds - shiftDays * DAY
        val day = rule.dayOfMonthIndicator + shiftDays
        val week = weekOf(rule.month, rule.dayOfMonthIndicator, day) ?: continue
        // POSIX d: Sunday = 0. java DayOfWeek: Monday = 1 .. Sunday = 7.
        val d = Math.floorMod(dow.value + shiftDays, 7)
        val suffix = if (time == 2 * HOUR) "" else "/" + hms(time)
        return "M${rule.month.value}.$week.$d$suffix"
    }
    return null
}

/**
 * POSIX week (1..4, or 5 = last) for "weekday on or after [day]" ([original] > 0) or
 * "weekday on or before last day + 1 + [day]" ([original] < 0), or null if not exact.
 */
private fun weekOf(month: Month, original: Int, day: Int): Int? = when {
    original < 0 -> if (day == -1) 5 else null
    day in 1..22 && (day - 1) % 7 == 0 -> (day + 6) / 7
    // java.time writes "last Sunday" as "Sunday on or after length - 6" for fixed-length months.
    month != Month.FEBRUARY && day == month.maxLength() - 6 -> 5
    else -> null
}

/** POSIX offset: west-positive, `h`, `h:mm` or `h:mm:ss`. */
private fun posixOffset(offset: ZoneOffset): String {
    val west = -offset.totalSeconds
    return (if (west < 0) "-" else "") + hms(Math.abs(west))
}

private fun hms(seconds: Int): String {
    val h = seconds / HOUR
    val m = seconds % HOUR / 60
    val s = seconds % 60
    return when {
        s != 0 -> "$h:${two(m)}:${two(s)}"
        m != 0 -> "$h:${two(m)}"
        else -> "$h"
    }
}

// Plain string building, not String.format: the default locale could change the digits.
private fun two(n: Int): String = n.toString().padStart(2, '0')

private const val HOUR = 3600
private const val DAY = 24 * HOUR
