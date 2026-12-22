package com.albumdisplay.app.phonelink

import android.media.session.PlaybackState

/**
 * Milliseconds until the song ends, or null when that cannot be known: not playing, no length, no position. All times
 * are SystemClock.elapsedRealtime. The position moves on only while really playing, at the playback speed (0 counts as
 * 1; a negative speed gives null), and the time left is the content left divided by that speed: a podcast at 1.5x ends
 * sooner than its length says. [startedAtMs] is set only when the position is still the song before's ([SongClock]):
 * the song is then taken to have started at that time.
 */
fun songLeftMs(
    state: Int, positionMs: Long, positionAtMs: Long, speed: Float, durationMs: Long, startedAtMs: Long?, nowMs: Long,
): Long? {
    if (playbackStateName(state) != "playing" || durationMs <= 0 || speed < 0f) return null
    val rate = if (speed == 0f) 1f else speed
    val position = if (startedAtMs != null) {
        ((nowMs - startedAtMs) * rate).toLong()
    } else if (positionMs < 0) {
        return null  // position unknown
    } else if (state == PlaybackState.STATE_PLAYING) {
        positionMs + ((nowMs - positionAtMs).coerceAtLeast(0) * rate).toLong()
    } else {
        positionMs
    }
    if (position < 0) return null
    return ((durationMs - position) / rate).toLong().coerceIn(0, (durationMs / rate).toLong())
}

/** The display's word for a media session's [PlaybackState] state: playing, paused, or stopped for anything else. */
fun playbackStateName(state: Int): String = when (state) {
    PlaybackState.STATE_PLAYING,
    PlaybackState.STATE_BUFFERING,
    PlaybackState.STATE_CONNECTING,
    PlaybackState.STATE_SKIPPING_TO_NEXT,
    PlaybackState.STATE_SKIPPING_TO_PREVIOUS,
    PlaybackState.STATE_SKIPPING_TO_QUEUE_ITEM,
    PlaybackState.STATE_FAST_FORWARDING,
    PlaybackState.STATE_REWINDING -> "playing"
    PlaybackState.STATE_PAUSED -> "paused"
    else -> "stopped"
}
