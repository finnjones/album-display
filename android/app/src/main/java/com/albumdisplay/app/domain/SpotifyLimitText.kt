package com.albumdisplay.app.domain

import com.albumdisplay.app.api.SpotifyLimit
import java.time.Instant
import java.time.ZoneId
import java.time.format.DateTimeFormatter
import java.util.Locale

/**
 * The Home screen's line for a display error. While Spotify has asked the display to wait (firmware release 10 on),
 * it says which limit and when checks resume; otherwise it is the raw error code, as before.
 */
fun displayErrorText(lastError: String, limit: SpotifyLimit?, nowMillis: Long, zone: ZoneId): String {
    if (lastError != "spotify_rate_limited" || limit == null) return "Display error: $lastError"
    val which = when (limit.lastReason) {
        "quota" -> " (its daily limit)"
        "rate" -> " (its short-term limit)"
        else -> ""
    }
    if (limit.mode != "held" || limit.holdS <= 0) return "Spotify limited the display's checks$which. Checking again."
    val now = Instant.ofEpochMilli(nowMillis).atZone(zone)
    val resume = now.plusSeconds(limit.holdS)
    val time = resume.format(DateTimeFormatter.ofPattern("HH:mm", Locale.UK))
    val day = when (resume.toLocalDate()) {
        now.toLocalDate() -> ""
        now.toLocalDate().plusDays(1) -> "tomorrow "
        else -> resume.format(DateTimeFormatter.ofPattern("EEE d MMM ", Locale.UK))
    }
    return "Spotify asked the display to wait$which. The cover will update again from about $day$time."
}
