package com.albumdisplay.app.domain

import com.albumdisplay.app.api.DisplayState
import com.albumdisplay.app.api.WifiHistory

data class HealthLine(val text: String, val error: Boolean = false)

private const val SEP = " · "

/** The Settings health lines, in display order; each is left out when the display did not report its data. */
fun healthLines(s: DisplayState, h: WifiHistory?): List<HealthLine> = listOfNotNull(
    signalLine(s),
    dropsLine(s),
    rejoinsLine(s),
    gotThroughLine(s),
    historyLine(h),
    runningLine(s),
    memoryLine(s),
    spotifyLine(s),
    phoneLinkLine(s),
)

private fun signalLine(s: DisplayState): HealthLine? {
    val w = s.wifi ?: return null
    val rssi = w.rssi ?: return null
    val channel = if (w.channel != 0) "${SEP}channel ${w.channel}" else ""
    val accessPoint = if (w.bssid.isNotEmpty()) "${SEP}access point ${w.bssid}" else ""
    return HealthLine("Wi-Fi signal $rssi dBm (${w.quality.replace('_', ' ')})$channel$accessPoint")
}

private fun dropsLine(s: DisplayState): HealthLine? {
    val w = s.wifi ?: return null
    val n = w.drops
    if (n <= 0) return null
    val reason = if (w.lastDrop.isNotEmpty()) "${SEP}last reason: ${w.lastDrop.replace('_', ' ')}" else ""
    return HealthLine("Dropped $n ${times(n)} since power-on$reason")
}

/** Times the display left the network and joined again by itself, because nothing was getting through. */
private fun rejoinsLine(s: DisplayState): HealthLine? {
    val n = s.wifi?.rejoins ?: return null
    if (n <= 0) return null
    return HealthLine("Re-joined by itself $n ${times(n)} since power-on")
}

/** The probe is only sent after 30 s with nothing getting through, and some routers never answer it. */
private fun gotThroughLine(s: DisplayState): HealthLine? {
    val w = s.wifi ?: return null
    val since = w.sinceOkS
    val last = when {
        since == null -> "Nothing has got through yet"
        since < 60 -> "Last got through $since s ago"
        else -> "Last got through ${duration(since)} ago"
    }
    return HealthLine("$last${SEP}probe answered by router: ${if (w.probeOk) "yes" else "not so far"}")
}

private fun times(n: Int) = if (n == 1) "time" else "times"

private fun historyLine(h: WifiHistory?): HealthLine? {
    if (h == null) return null
    val parts = mutableListOf<String>()
    h.rssiMin.filterNotNull().minOrNull()?.let { parts += "weakest $it dBm" }
    longestGap(h.ok)?.let { (length, ago) ->
        parts += "longest gap $length min, ${if (ago == 0) "just now" else "$ago min ago"}"
    }
    if (parts.isEmpty()) return null
    return HealthLine("Last 2 hours: ${parts.joinToString(SEP)}")
}

/** (length, entries after the run) of the longest run of `false`; the most recent on a tie. */
private fun longestGap(ok: List<Boolean?>): Pair<Int, Int>? {
    var best: Pair<Int, Int>? = null
    var i = 0
    while (i < ok.size) {
        if (ok[i] == false) {
            var j = i
            while (j < ok.size && ok[j] == false) j++
            val length = j - i
            if (best == null || length >= best.first) best = length to (ok.size - j)
            i = j
        } else i++
    }
    return best
}

private fun runningLine(s: DisplayState): HealthLine? {
    val up = s.uptimeS ?: return null
    val start = when (s.lastReset) {
        "power_on" -> "power on" to false
        "brownout" -> "power dip, Wi-Fi on reduced power until restarted" to true
        "panic", "watchdog" -> "crash" to true
        "software" -> "restart" to false
        else -> "unknown" to false
    }
    return HealthLine("Running for ${duration(up)}${SEP}last start: ${start.first}", start.second)
}

private fun duration(seconds: Long): String {
    val minutes = seconds / 60
    return when {
        seconds < 60 -> "under a minute"
        minutes < 60 -> "$minutes min"
        minutes < 24 * 60 -> "${minutes / 60} h ${minutes % 60} min"
        else -> "${minutes / (24 * 60)} d ${minutes % (24 * 60) / 60} h"
    }
}

private fun memoryLine(s: DisplayState): HealthLine? {
    val heap = s.heap ?: return null
    val poll = s.poll ?: return null
    return HealthLine(
        "Memory free ${heap.free / 1000} KB, largest block ${heap.largest / 1000} KB, " +
            "lowest ${heap.minFree / 1000} KB${SEP}" +
            "Spotify checks ${poll.ok} ok, ${poll.failed} failed, ${poll.opened} new connections, ${poll.reused} reused",
    )
}

/** Requests to Spotify and its limits (firmware release 10 on); flagged while Spotify has the display waiting. */
private fun spotifyLine(s: DisplayState): HealthLine? {
    val l = s.spotifyLimit ?: return null
    val pace = when (l.mode) {
        "normal" -> "normal pace"
        "held" -> "waiting for Spotify, ${duration(l.holdS)} left"
        "ramp" -> "slower for 30 min after a wait"
        "slow" -> "one check a minute for a day after a repeat limit"
        "capped" -> "one check a minute, hourly or daily cap reached"
        else -> l.mode
    }
    val last = when (l.lastReason) {
        "quota" -> "daily limit"
        "rate" -> "short-term limit"
        else -> null
    }?.let { kind ->
        val wait = if (l.lastRetryAfterS > 0) ", asked to wait ${duration(l.lastRetryAfterS)}" else ""
        val ago = l.lastAgoS?.let { ", ${duration(it)} ago" } ?: ""
        "${SEP}last limit: $kind$wait$ago"
    } ?: ""
    return HealthLine(
        "Spotify requests ${l.lastHour} in the last hour, ${l.lastDay} in the last day$SEP$pace$last",
        l.mode == "held",
    )
}

/** The phone link (firmware with it only); left out until the phone has sent something. Never an error. */
private fun phoneLinkLine(s: DisplayState): HealthLine? {
    val p = s.phoneLink ?: return null
    if (p.lastS == null && p.messages == 0L) return null
    val standing = if (p.live && p.standing.isNotEmpty()) ", ${p.standing}" else ""
    val remote = if (p.live && p.remote) ", playing on another device" else ""
    val state = if (p.live) "live$standing$remote" + (p.lastS?.let { ", last message $it s ago" } ?: "") else "not live"
    val messages = "${p.messages} ${if (p.messages == 1L) "message" else "messages"}"
    val pictures = "${p.pictures} ${if (p.pictures == 1L) "picture" else "pictures"}"
    // Both counts, even when only one is above 0; older firmware sends neither.
    val ends = if (p.live && p.standing.isNotEmpty() && (p.missedEnds > 0 || p.overruled > 0)) {
        "${SEP}song ends missed ${p.missedEnds}, overruled ${p.overruled}"
    } else ""
    return HealthLine("Phone link $state$SEP$messages, $pictures since start$ends")
}
