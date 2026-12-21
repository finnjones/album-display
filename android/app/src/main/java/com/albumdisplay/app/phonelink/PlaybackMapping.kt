package com.albumdisplay.app.phonelink

import android.media.session.PlaybackState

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
