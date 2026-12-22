package com.albumdisplay.app.phonelink

import android.media.session.PlaybackState

/**
 * Milliseconds until the song ends, or null when that cannot be known: not playing, no length, no position. All times
 * are SystemClock.elapsedRealtime. The position moves on only while really playing. A position stamped well before
 * [songSinceMs] (when the service first saw this song) belongs to the song before, so the song is taken to have
 * started then.
 */
fun songLeftMs(
    state: Int, positionMs: Long, positionAtMs: Long, speed: Float, durationMs: Long, songSinceMs: Long?, nowMs: Long,
): Long? {
    if (playbackStateName(state) != "playing" || durationMs <= 0) return null
    val position = if (songSinceMs != null && positionAtMs < songSinceMs - STALE_POSITION_MS) {
        nowMs - songSinceMs
    } else if (positionMs < 0) {
        return null  // position unknown
    } else if (state == PlaybackState.STATE_PLAYING) {
        positionMs + ((nowMs - positionAtMs).coerceAtLeast(0) * (if (speed == 0f) 1f else speed)).toLong()
    } else {
        positionMs
    }
    if (position < 0) return null
    return (durationMs - position).coerceIn(0, durationMs)
}

private const val STALE_POSITION_MS = 1_000L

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
