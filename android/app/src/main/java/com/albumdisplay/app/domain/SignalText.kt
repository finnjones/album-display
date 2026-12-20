package com.albumdisplay.app.domain

import com.albumdisplay.app.data.SeenSignal

/** Every user-facing word about the display's Wi-Fi signal, as pure functions. */
object SignalMessages {
    const val RECONNECTING = "Reconnecting…"
    const val UNREACHABLE = "Can't reach the display"
    const val UNREACHABLE_WEAK = "Can't reach the display. Its Wi-Fi signal was weak when last seen."
    const val WEAK_NOTICE = "The display's Wi-Fi signal is weak. Covers may be slow to change."
    const val WEAK_MEMORY_MS = 24 * 60 * 60 * 1000L
}

fun bandLabel(quality: String): String? = when (quality) {
    "good" -> "Good"
    "fair" -> "Fair"
    "weak" -> "Weak"
    "very_weak" -> "Very weak"
    else -> null
}

fun bandBars(quality: String): Int = when (quality) {
    "good" -> 4
    "fair" -> 3
    "weak" -> 2
    "very_weak" -> 1
    else -> 0
}

fun showWeakNotice(quality: String, lastError: String): Boolean =
    quality == "very_weak" ||
        (quality == "weak" && (lastError == "spotify_unreachable" || lastError == "cover_download_failed"))

fun unreachableText(last: SeenSignal?, nowMs: Long): String {
    val weak = last != null &&
        (last.band == "weak" || last.band == "very_weak") &&
        nowMs - last.atMs in 0..SignalMessages.WEAK_MEMORY_MS
    return if (weak) SignalMessages.UNREACHABLE_WEAK else SignalMessages.UNREACHABLE
}
