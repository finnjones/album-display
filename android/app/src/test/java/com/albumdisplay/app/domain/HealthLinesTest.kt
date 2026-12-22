package com.albumdisplay.app.domain

import com.albumdisplay.app.api.DisplayState
import com.albumdisplay.app.api.HeapState
import com.albumdisplay.app.api.PhoneLinkStats
import com.albumdisplay.app.api.PollStats
import com.albumdisplay.app.api.PowerState
import com.albumdisplay.app.api.SpotifyLimit
import com.albumdisplay.app.api.WifiHistory
import com.albumdisplay.app.api.WifiState
import org.junit.Assert.assertEquals
import org.junit.Test

class HealthLinesTest {
    private fun state(
        wifi: WifiState? = WifiState(rssi = -71, quality = "fair", channel = 6, drops = 2),
        uptimeS: Long? = 11520,
        lastReset: String? = "power_on",
        heap: HeapState? = HeapState(free = 41000, largest = 30000, minFree = 21000),
        poll: PollStats? = PollStats(ok = 5123, failed = 17, opened = 5140, reused = 0),
    ) = DisplayState(
        power = PowerState(true, "schedule", 0, null),
        brightness = 50, cover = null, spotify = "linked", clockSynced = true, lastError = "",
        wifi = wifi, uptimeS = uptimeS, lastReset = lastReset, heap = heap, poll = poll,
    )

    private fun history(
        ok: List<Boolean?>,
        rssi: List<Int?> = List(ok.size) { -60 },
    ) = WifiHistory(minutes = 120, rssiMin = rssi, ok = ok)

    private val full = WifiState(
        rssi = -71, quality = "fair", bssid = "aa:bb:cc:dd:ee:ff", channel = 6,
        drops = 2, rejoins = 1, lastDrop = "beacon_timeout", sinceOkS = 3, probeOk = true,
    )

    private fun List<HealthLine>.starting(prefix: String) = first { it.text.startsWith(prefix) }

    @Test fun allSevenLines() {
        val rssi = List<Int?>(120) { if (it == 50) -88 else -60 }
        val ok = List<Boolean?>(120) { it !in 94..99 }
        assertEquals(listOf(
            HealthLine("Wi-Fi signal -71 dBm (fair) · channel 6 · access point aa:bb:cc:dd:ee:ff"),
            HealthLine("Dropped 2 times since power-on · last reason: beacon timeout"),
            HealthLine("Re-joined by itself 1 time since power-on"),
            HealthLine("Last got through 3 s ago · probe answered by router: yes"),
            HealthLine("Last 2 hours: weakest -88 dBm · longest gap 6 min, 20 min ago"),
            HealthLine("Running for 3 h 12 min · last start: power on"),
            HealthLine("Memory free 41 KB, largest block 30 KB, lowest 21 KB · " +
                "Spotify checks 5123 ok, 17 failed, 5140 new connections, 0 reused"),
        ), healthLines(state(wifi = full), history(ok, rssi)))
    }

    @Test fun spotifyLineAtNormalPace() {
        val lines = healthLines(state().copy(spotifyLimit = SpotifyLimit(lastHour = 120, lastDay = 2400)), null)
        assertEquals(
            HealthLine("Spotify requests 120 in the last hour, 2400 in the last day · normal pace"),
            lines.starting("Spotify requests"),
        )
        assertEquals(lines.last(), lines.starting("Spotify requests"))
    }

    @Test fun spotifyLineWhileWaitingIsFlaggedAndNamesTheLastLimit() {
        val limit = SpotifyLimit(
            mode = "held", holdS = 17866, lastReason = "quota", lastRetryAfterS = 17867, lastAgoS = 1,
            hits = 1, lastHour = 3, lastDay = 980,
        )
        assertEquals(
            HealthLine(
                "Spotify requests 3 in the last hour, 980 in the last day · waiting for Spotify, 4 h 57 min left · " +
                    "last limit: daily limit, asked to wait 4 h 57 min, under a minute ago",
                error = true,
            ),
            healthLines(state().copy(spotifyLimit = limit), null).starting("Spotify requests"),
        )
    }

    @Test fun spotifyLineOtherPaces() {
        fun line(l: SpotifyLimit) = healthLines(state().copy(spotifyLimit = l), null).starting("Spotify requests").text
        assertEquals(
            "Spotify requests 0 in the last hour, 0 in the last day · slower for 30 min after a wait · " +
                "last limit: short-term limit, asked to wait under a minute, 2 h 0 min ago",
            line(SpotifyLimit(mode = "ramp", lastReason = "rate", lastRetryAfterS = 5, lastAgoS = 7200)),
        )
        assertEquals(
            "Spotify requests 0 in the last hour, 0 in the last day · one check a minute for a day after a repeat limit · " +
                "last limit: daily limit",
            line(SpotifyLimit(mode = "slow", lastReason = "quota")),
        )
        assertEquals(
            "Spotify requests 450 in the last hour, 3000 in the last day · one check a minute, hourly or daily cap reached",
            line(SpotifyLimit(mode = "capped", lastHour = 450, lastDay = 3000)),
        )
        assertEquals("Spotify requests 0 in the last hour, 0 in the last day · future_mode", line(SpotifyLimit(mode = "future_mode")))
    }

    @Test fun phoneLineLiveAndNotLive() {
        fun line(p: PhoneLinkStats?) = healthLines(state().copy(phoneLink = p), null).filter { it.text.startsWith("Phone link") }
        assertEquals(
            listOf(HealthLine("Phone link live, last message 12 s ago · 34 messages, 1 picture since start")),
            line(PhoneLinkStats(true, 12, 34, 1)),
        )
        assertEquals(
            listOf(HealthLine("Phone link not live · 34 messages, 0 pictures since start")),
            line(PhoneLinkStats(false, 700, 34, 0)),
        )
        assertEquals(
            listOf(HealthLine("Phone link not live · 1 message, 2 pictures since start")),
            line(PhoneLinkStats(false, null, 1, 2)),
        )
    }

    @Test fun phoneLineShowsTheStanding() {
        fun line(p: PhoneLinkStats) = healthLines(state().copy(phoneLink = p), null).single { it.text.startsWith("Phone link") }
        assertEquals(
            HealthLine("Phone link live, watched, playing on another device, last message 12 s ago · 34 messages, 1 picture since start · song ends missed 2, overruled 1"),
            line(PhoneLinkStats(true, 12, 34, 1, "watched", true, 2, 1)),
        )
        assertEquals(
            HealthLine("Phone link live, trusted, last message 12 s ago · 34 messages, 1 picture since start"),
            line(PhoneLinkStats(true, 12, 34, 1, "trusted")),
        )
        // One count above 0 still shows both.
        assertEquals(
            HealthLine("Phone link live, overruled, last message 12 s ago · 34 messages, 1 picture since start · song ends missed 0, overruled 1"),
            line(PhoneLinkStats(true, 12, 34, 1, "overruled", false, 0, 1)),
        )
        assertEquals(
            HealthLine("Phone link live, watched, last message 12 s ago · 34 messages, 1 picture since start · song ends missed 3, overruled 0"),
            line(PhoneLinkStats(true, 12, 34, 1, "watched", false, 3, 0)),
        )
    }

    @Test fun phoneLineSaysAnotherDeviceOnlyWhileLive() {
        fun line(p: PhoneLinkStats) = healthLines(state().copy(phoneLink = p), null).single { it.text.startsWith("Phone link") }
        assertEquals(
            HealthLine("Phone link not live · 34 messages, 0 pictures since start"),
            line(PhoneLinkStats(false, 700, 34, 0, "off", true, 0, 0)),
        )
    }

    @Test fun phoneLineIsTodaysWhenFirmwareSendsNoStanding() {
        fun line(p: PhoneLinkStats) = healthLines(state().copy(phoneLink = p), null).single { it.text.startsWith("Phone link") }
        assertEquals(
            HealthLine("Phone link live, last message 12 s ago · 34 messages, 1 picture since start"),
            line(PhoneLinkStats(true, 12, 34, 1)),
        )
    }

    @Test fun phoneLineLeftOutWithoutDataOrActivity() {
        assertEquals(0, healthLines(state(), null).count { it.text.startsWith("Phone link") })
        assertEquals(0, healthLines(state().copy(phoneLink = PhoneLinkStats()), null).count { it.text.startsWith("Phone link") })
    }

    @Test fun phoneLineComesRightAfterSpotify() {
        val lines = healthLines(state().copy(spotifyLimit = SpotifyLimit(), phoneLink = PhoneLinkStats(true, 3, 5, 0)), null)
        assertEquals(lines.indexOf(lines.starting("Spotify requests")) + 1, lines.indexOf(lines.starting("Phone link")))
    }

    @Test fun accessPointAndDropReasonLeftOutWhenBlank() {
        val lines = healthLines(state(wifi = full.copy(bssid = "", lastDrop = "")), null)
        assertEquals(HealthLine("Wi-Fi signal -71 dBm (fair) · channel 6"), lines[0])
        assertEquals(HealthLine("Dropped 2 times since power-on"), lines[1])
    }

    @Test fun noRejoinLineAtZeroAndPlural() {
        val zero = healthLines(state(wifi = full.copy(rejoins = 0)), null)
        assertEquals(false, zero.any { it.text.startsWith("Re-joined") })
        val three = healthLines(state(wifi = full.copy(rejoins = 3)), null)
        assertEquals(HealthLine("Re-joined by itself 3 times since power-on"), three.starting("Re-joined"))
    }

    @Test fun rejoinLineShowsWithoutADrop() {
        val lines = healthLines(state(wifi = full.copy(drops = 0, lastDrop = "")), null)
        assertEquals(false, lines.any { it.text.startsWith("Dropped") })
        assertEquals(HealthLine("Re-joined by itself 1 time since power-on"), lines[1])
    }

    @Test fun lastGotThroughTimes() {
        fun line(s: Long?, probe: Boolean = true) =
            healthLines(state(wifi = full.copy(sinceOkS = s, probeOk = probe)), null)
                .first { it.text.contains("probe answered") }.text
        assertEquals("Last got through 0 s ago · probe answered by router: yes", line(0))
        assertEquals("Last got through 59 s ago · probe answered by router: yes", line(59))
        assertEquals("Last got through 1 min ago · probe answered by router: yes", line(60))
        assertEquals("Last got through 3 h 12 min ago · probe answered by router: yes", line(11520))
        assertEquals("Nothing has got through yet · probe answered by router: not so far", line(null, probe = false))
        assertEquals("Last got through 3 s ago · probe answered by router: not so far", line(3, probe = false))
    }

    @Test fun noDropsLineAtZeroAndSingular() {
        val zero = healthLines(state(wifi = WifiState(rssi = -71, quality = "fair", channel = 6, drops = 0)), null)
        assertEquals(false, zero.any { it.text.startsWith("Dropped") })
        val one = healthLines(state(wifi = WifiState(rssi = -71, quality = "fair", channel = 6, drops = 1)), null)
        assertEquals(HealthLine("Dropped 1 time since power-on"), one[1])
    }

    @Test fun channelLeftOutAtZero() {
        val lines = healthLines(state(wifi = WifiState(rssi = -71, quality = "fair", channel = 0)), null)
        assertEquals(HealthLine("Wi-Fi signal -71 dBm (fair)"), lines[0])
    }

    @Test fun historyWithoutGapOrFigure() {
        val noGap = healthLines(state(), history(List(10) { true }, List(10) { if (it == 3) -88 else -60 }))
        assertEquals(HealthLine("Last 2 hours: weakest -88 dBm"), noGap.starting("Last 2 hours"))
        val noFigure = healthLines(state(), history(listOf(true, false, false, false), List(4) { null }))
        assertEquals(HealthLine("Last 2 hours: longest gap 3 min, just now"), noFigure.starting("Last 2 hours"))
        val neither = healthLines(state(), history(List(4) { true }, List(4) { null }))
        assertEquals(false, neither.any { it.text.startsWith("Last 2 hours") })
        val none = healthLines(state(), null)
        assertEquals(false, none.any { it.text.startsWith("Last 2 hours") })
    }

    @Test fun nullMinutesBreakAGap() {
        val lines = healthLines(state(), history(listOf(false, false, null, false), List(4) { null }))
        assertEquals(HealthLine("Last 2 hours: longest gap 2 min, 2 min ago"), lines.starting("Last 2 hours"))
    }

    @Test fun laterGapWinsATie() {
        val lines = healthLines(state(), history(listOf(false, false, true, false, false, true), List(6) { null }))
        assertEquals(HealthLine("Last 2 hours: longest gap 2 min, 1 min ago"), lines.starting("Last 2 hours"))
    }

    @Test fun brownoutAndCrashAreErrors() {
        val brown = healthLines(state(uptimeS = 300, lastReset = "brownout"), null).first { it.text.startsWith("Running") }
        assertEquals(HealthLine("Running for 5 min · last start: power dip, Wi-Fi on reduced power until restarted", error = true), brown)
        for (r in listOf("panic", "watchdog")) {
            val l = healthLines(state(uptimeS = 300, lastReset = r), null).first { it.text.startsWith("Running") }
            assertEquals(HealthLine("Running for 5 min · last start: crash", error = true), l)
        }
    }

    @Test fun softwareAndOtherResets() {
        assertEquals("Running for 5 min · last start: restart",
            healthLines(state(uptimeS = 300, lastReset = "software"), null).first { it.text.startsWith("Running") }.text)
        assertEquals("Running for 5 min · last start: unknown",
            healthLines(state(uptimeS = 300, lastReset = "other"), null).first { it.text.startsWith("Running") }.text)
    }

    @Test fun durations() {
        fun run(s: Long) = healthLines(state(uptimeS = s), null).first { it.text.startsWith("Running") }.text
        assertEquals("Running for under a minute · last start: power on", run(59))
        assertEquals("Running for 12 min · last start: power on", run(720))
        assertEquals("Running for 3 h 12 min · last start: power on", run(11520))
        assertEquals("Running for 2 d 3 h · last start: power on", run(183600))
    }

    @Test fun veryWeakReadsWithASpace() {
        val l = healthLines(state(wifi = WifiState(rssi = -90, quality = "very_weak", channel = 11)), null)
        assertEquals(HealthLine("Wi-Fi signal -90 dBm (very weak) · channel 11"), l[0])
    }

    @Test fun oldFirmwareGivesNoLines() {
        assertEquals(emptyList<HealthLine>(),
            healthLines(state(wifi = null, uptimeS = null, lastReset = null, heap = null, poll = null), null))
    }
}
