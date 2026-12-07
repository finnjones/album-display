package com.albumdisplay.app.time

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import java.time.DayOfWeek
import java.time.Instant
import java.time.LocalDate
import java.time.LocalTime
import java.time.Month
import java.time.ZoneId
import java.time.ZoneOffset
import java.time.temporal.TemporalAdjusters
import java.time.zone.ZoneOffsetTransitionRule
import java.time.zone.ZoneOffsetTransitionRule.TimeDefinition
import java.time.zone.ZoneRules

class PosixTzTest {
    // Brief's cases.
    @Test fun sydney() = assertEquals("STD-10DST-11,M10.1.0,M4.1.0/3", posixTzFor(ZoneId.of("Australia/Sydney")))
    @Test fun london() = assertEquals("STD0DST-1,M3.5.0/1,M10.5.0", posixTzFor(ZoneId.of("Europe/London")))
    @Test fun newYork() = assertEquals("STD5DST4,M3.2.0,M11.1.0", posixTzFor(ZoneId.of("America/New_York")))
    @Test fun kolkata() = assertEquals("STD-5:30", posixTzFor(ZoneId.of("Asia/Kolkata")))
    @Test fun lordHowe() = assertEquals("STD-10:30DST-11,M10.1.0,M4.1.0", posixTzFor(ZoneId.of("Australia/Lord_Howe")))

    @Test fun fitsFirmwareRules() = ZoneId.getAvailableZoneIds().forEach { id ->
        val s = posixTzFor(ZoneId.of(id))
        assertTrue(id, s.isNotEmpty() && s.length <= 64 && ' ' !in s)
    }

    // Southern hemisphere: java lists the April (end) rule before the September (start) rule.
    // Start/end must be chosen by offset direction, not list order.
    @Test fun aucklandPicksStartByOffsetDirection() =
        assertEquals("STD-12DST-13,M9.5.0,M4.1.0/3", posixTzFor(ZoneId.of("Pacific/Auckland")))

    @Test fun chathamKeepsMinutesInRuleTimes() =
        assertEquals("STD-12:45DST-13:45,M9.5.0/2:45,M4.1.0/3:45", posixTzFor(ZoneId.of("Pacific/Chatham")))

    // Nuuk: DST starts at 01:00 UTC with std -2, i.e. 23:00 on the Saturday before the last
    // Sunday of March. That is not an exact Mm.w.d rule, so fall back to the offset at `now`.
    @Test fun nuukNegativeWallHourFallsBackToFixedOffset() {
        assertEquals("STD2", posixTzFor(ZoneId.of("America/Nuuk"), Instant.parse("2027-01-15T00:00:00Z")))
        assertEquals("STD1", posixTzFor(ZoneId.of("America/Nuuk"), Instant.parse("2027-07-15T00:00:00Z")))
    }

    // Santiago: transitions at 00:00 on the Sunday on or after the 2nd, not a week boundary.
    // Written as 24:00 on the Saturday on or after the 1st (the first Saturday).
    @Test fun santiagoUsesPreviousDayAt24() =
        assertEquals("STD4DST3,M9.1.6/24,M4.1.6/24", posixTzFor(ZoneId.of("America/Santiago")))

    // Cairo: DST starts 00:00 on the last Friday of April and ends 24:00 on the last Thursday
    // of October; the 24:00 is emitted as is.
    @Test fun cairoEmitsHour24Unshifted() =
        assertEquals("STD-2DST-3,M4.5.5/0,M10.5.4/24", posixTzFor(ZoneId.of("Africa/Cairo")))

    // Synthetic zone: start rule 01:00 UTC on Sunday>=26 March with std -2 is 23:00 on
    // Saturday>=25, i.e. the last Saturday of March: exact, so the day shifts.
    @Test fun negativeWallHourShiftsDayWhenExact() {
        val std = ZoneOffset.ofHours(-2)
        val dst = ZoneOffset.ofHours(-1)
        val rules = rulesOf(
            std,
            ZoneOffsetTransitionRule.of(Month.MARCH, 26, DayOfWeek.SUNDAY, LocalTime.of(1, 0), false, TimeDefinition.UTC, std, std, dst),
            ZoneOffsetTransitionRule.of(Month.OCTOBER, 25, DayOfWeek.SUNDAY, LocalTime.of(1, 0), false, TimeDefinition.UTC, std, dst, std),
        )
        assertEquals("STD2DST1,M3.5.6/23,M10.5.0/0", posixTzFor(rules, Instant.EPOCH))
    }

    // Synthetic zone: 24:00 on Sunday>=1 March stays /24; 24:00 on Sunday>=7 September is not a
    // week boundary, but 00:00 on Monday>=8 (the second Monday) is.
    @Test fun endOfDayHourIs24OrShiftsDayWhenExact() {
        val std = ZoneOffset.ofHours(1)
        val dst = ZoneOffset.ofHours(2)
        val rules = rulesOf(
            std,
            ZoneOffsetTransitionRule.of(Month.MARCH, 1, DayOfWeek.SUNDAY, LocalTime.MIDNIGHT, true, TimeDefinition.WALL, std, dst, std),
            ZoneOffsetTransitionRule.of(Month.SEPTEMBER, 7, DayOfWeek.SUNDAY, LocalTime.MIDNIGHT, true, TimeDefinition.WALL, std, std, dst),
        )
        assertEquals("STD-1DST-2,M9.2.1/0,M3.1.0/24", posixTzFor(rules, Instant.EPOCH))
    }

    // Synthetic zone: 23:00 UTC with +2 before is 25:00 wall on Sunday>=1, i.e. 01:00 on
    // Monday>=2: hour > 24 and no exact shifted form, so the zone falls back to `now`'s offset.
    @Test fun hourOver24FallsBackWhenNotExact() {
        val std = ZoneOffset.ofHours(1)
        val dst = ZoneOffset.ofHours(2)
        val rules = rulesOf(
            std,
            ZoneOffsetTransitionRule.of(Month.MARCH, -1, DayOfWeek.SUNDAY, LocalTime.of(2, 0), false, TimeDefinition.WALL, std, std, dst),
            ZoneOffsetTransitionRule.of(Month.OCTOBER, 1, DayOfWeek.SUNDAY, LocalTime.of(23, 0), false, TimeDefinition.UTC, std, dst, std),
        )
        assertEquals("STD-1", posixTzFor(rules, Instant.parse("2027-01-15T00:00:00Z")))
    }

    // Every emitted string uses only forms newlib parses, with rule times in 0..24h.
    @Test fun everyZoneUsesNewlibForms() = ZoneId.getAvailableZoneIds().forEach { id ->
        val s = posixTzFor(ZoneId.of(id))
        val m = FULL.matchEntire(s)
        assertTrue("$id -> $s", m != null)
        RULE.findAll(s).forEach { r ->
            val hour = r.groupValues[4].ifEmpty { "2" }.toInt()
            val rest = r.groupValues[5] + r.groupValues[6]
            assertTrue("$id -> $s", hour in 0..23 || (hour == 24 && rest.isEmpty()))
        }
    }

    // For every zone that gets DST rules, the rules give the same instants as java.time.
    @Test fun dstRulesMatchJavaTransitions() {
        var checked = 0
        ZoneId.getAvailableZoneIds().sorted().forEach { id ->
            val s = posixTzFor(ZoneId.of(id))
            if (!s.contains(',')) return@forEach
            checked++
            val p = parse(s)
            val rules = ZoneId.of(id).rules
            for (year in 2027..2035) {
                for (r in rules.transitionRules) {
                    val t = r.createTransition(year)
                    val raising = t.offsetAfter.totalSeconds > t.offsetBefore.totalSeconds
                    val mine = if (raising) p.start.instant(year, p.std) else p.end.instant(year, p.dst)
                    assertEquals("$id $year $s", t.instant, mine)
                }
            }
        }
        assertTrue("checked $checked zones", checked > 50)
    }

    // Zones that fall back get the offset in force at `now`.
    @Test fun fixedStringsMatchOffsetAtNow() {
        val now = Instant.parse("2027-01-15T00:00:00Z")
        ZoneId.getAvailableZoneIds().forEach { id ->
            val s = posixTzFor(ZoneId.of(id), now)
            if (s.contains(',')) return@forEach
            assertEquals("$id -> $s", ZoneId.of(id).rules.getOffset(now), parse(s).std)
        }
    }

    private fun rulesOf(std: ZoneOffset, vararg last: ZoneOffsetTransitionRule): ZoneRules =
        ZoneRules.of(std, std, emptyList(), emptyList(), last.toList())

    private class Rule(val month: Int, val week: Int, val dow: Int, val seconds: Int) {
        fun instant(year: Int, offsetBefore: ZoneOffset): Instant {
            val first = LocalDate.of(year, month, 1)
            val day = DayOfWeek.of(if (dow == 0) 7 else dow)
            val date = if (week == 5) {
                first.with(TemporalAdjusters.lastInMonth(day))
            } else {
                first.with(TemporalAdjusters.firstInMonth(day)).plusWeeks(week - 1L)
            }
            return date.atStartOfDay().plusSeconds(seconds.toLong()).toInstant(offsetBefore)
        }
    }

    private class Parsed(val std: ZoneOffset, val dst: ZoneOffset, val start: Rule, val end: Rule)

    private fun parse(s: String): Parsed {
        val m = FULL.matchEntire(s) ?: error("unparseable $s")
        val std = javaOffset(m.groupValues[1])
        if (m.groupValues[2].isEmpty()) return Parsed(std, std, Rule(1, 1, 0, 0), Rule(1, 1, 0, 0))
        val dst = javaOffset(m.groupValues[2])
        val rules = RULE.findAll(s).map { r ->
            val (mo, w, d) = r.destructured
            val h = r.groupValues[4].ifEmpty { "2" }.toInt()
            val mm = r.groupValues[5].ifEmpty { "0" }.toInt()
            val ss = r.groupValues[6].ifEmpty { "0" }.toInt()
            Rule(mo.toInt(), w.toInt(), d.toInt(), h * 3600 + mm * 60 + ss)
        }.toList()
        return Parsed(std, dst, rules[0], rules[1])
    }

    /** POSIX offsets are west-positive; java's are east-positive. */
    private fun javaOffset(posix: String): ZoneOffset {
        val neg = posix.startsWith("-")
        val parts = posix.trimStart('-', '+').split(':').map { it.toInt() }
        val secs = parts[0] * 3600 + parts.getOrElse(1) { 0 } * 60 + parts.getOrElse(2) { 0 }
        return ZoneOffset.ofTotalSeconds(if (neg) secs else -secs)
    }

    private companion object {
        const val OFF = """-?\d{1,2}(?::\d{2}){0,2}"""
        const val RULE_SRC = """M(\d{1,2})\.([1-5])\.([0-6])(?:/(\d{1,2})(?::(\d{2}))?(?::(\d{2}))?)?"""
        val FULL = Regex("""STD($OFF)(?:DST($OFF),$RULE_SRC,$RULE_SRC)?""")
        val RULE = Regex(RULE_SRC)
    }
}
