package com.albumdisplay.app.phonelink

import android.media.session.PlaybackState
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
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

    private val playing = PlaybackState.STATE_PLAYING

    @Test fun leftIsLengthMinusTheMovedOnPosition() =
        assertEquals(187_000L, songLeftMs(playing, 60_000, 1_000, 1f, 257_000, null, 11_000))

    @Test fun speedMovesThePositionOnFasterAndTheTimeLeftIsContentOverSpeed() =
        assertEquals(88_500L, songLeftMs(playing, 60_000, 1_000, 2f, 257_000, null, 11_000))

    @Test fun aPodcastAtOneAndAHalfTimesEndsSooner() =
        assertEquals(60_000L, songLeftMs(playing, 167_000, 1_000, 1.5f, 257_000, null, 1_000))

    @Test fun theSongTakenToHaveStartedMovesOnAtTheSpeedToo() {
        assertEquals(60_000L, songLeftMs(playing, 250_000, 1_000, 1.5f, 150_000, 5_000, 45_000))
        assertEquals(0L, songLeftMs(playing, 250_000, 1_000, 2f, 100_000, 5_000, 500_000))
        assertEquals(50_000L, songLeftMs(playing, 250_000, 1_000, 2f, 100_000, 5_000, 5_000))
    }

    @Test fun aNegativeSpeedGivesNull() =
        assertNull(songLeftMs(playing, 60_000, 1_000, -1f, 257_000, null, 11_000))

    @Test fun speedZeroCountsAsOne() =
        assertEquals(187_000L, songLeftMs(playing, 60_000, 1_000, 0f, 257_000, null, 11_000))

    @Test fun positionFromBeforeTheSongIsIgnored() =
        assertEquals(260_500L, songLeftMs(playing, 250_000, 1_000, 1f, 261_000, 5_000, 5_500))

    @Test fun bufferingDoesNotMoveThePosition() =
        assertEquals(197_000L, songLeftMs(PlaybackState.STATE_BUFFERING, 60_000, 1_000, 1f, 257_000, null, 11_000))

    @Test fun unknownLengthPositionOrPausedGiveNull() {
        assertNull(songLeftMs(playing, 60_000, 1_000, 1f, 0, null, 11_000))
        assertNull(songLeftMs(playing, 60_000, 1_000, 1f, -1, null, 11_000))
        assertNull(songLeftMs(playing, -1, 1_000, 1f, 257_000, null, 11_000))
        assertNull(songLeftMs(PlaybackState.STATE_PAUSED, 60_000, 1_000, 1f, 257_000, null, 11_000))
        assertNull(songLeftMs(PlaybackState.STATE_STOPPED, 60_000, 1_000, 1f, 257_000, null, 11_000))
    }

    @Test fun leftIsNeverBelowZero() =
        assertEquals(0L, songLeftMs(playing, 250_000, 1_000, 1f, 257_000, null, 100_000))

    @Test fun leftIsNeverMoreThanTheLength() =
        assertEquals(257_000L, songLeftMs(playing, 0, 11_000, 1f, 257_000, null, 5_000))
}
