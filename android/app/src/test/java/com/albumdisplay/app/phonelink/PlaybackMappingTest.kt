package com.albumdisplay.app.phonelink

import android.media.session.PlaybackState
import org.junit.Assert.assertEquals
import org.junit.Test

class PlaybackMappingTest {
    @Test fun playing_like_states_are_playing() {
        listOf(
            PlaybackState.STATE_PLAYING, PlaybackState.STATE_BUFFERING, PlaybackState.STATE_CONNECTING,
            PlaybackState.STATE_SKIPPING_TO_NEXT, PlaybackState.STATE_SKIPPING_TO_PREVIOUS,
            PlaybackState.STATE_SKIPPING_TO_QUEUE_ITEM, PlaybackState.STATE_FAST_FORWARDING, PlaybackState.STATE_REWINDING,
        ).forEach { assertEquals("state $it", "playing", playbackStateName(it)) }
    }

    @Test fun paused_is_paused() = assertEquals("paused", playbackStateName(PlaybackState.STATE_PAUSED))

    @Test fun everything_else_is_stopped() {
        listOf(PlaybackState.STATE_NONE, PlaybackState.STATE_STOPPED, PlaybackState.STATE_ERROR, 99, -1)
            .forEach { assertEquals("state $it", "stopped", playbackStateName(it)) }
    }
}
