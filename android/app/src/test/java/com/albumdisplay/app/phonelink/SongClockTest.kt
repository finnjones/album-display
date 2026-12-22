package com.albumdisplay.app.phonelink

import android.media.session.PlaybackState
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

/** Each case reads the time left through [songLeftMs], as the service does, and wants it right to within 1 s. */
class SongClockTest {
    private val length = 300_000L

    private fun SongClock.left(position: Long, stamp: Long, now: Long, state: Int = PlaybackState.STATE_PLAYING) =
        songLeftMs(state, position, stamp, 1f, length, startedAtMs(stamp), now)

    private fun assertLeft(expected: Long, actual: Long?) =
        assertTrue("wanted $expected, got $actual", actual != null && Math.abs(actual - expected) <= 1_000)

    @Test fun metadataFirstThenPositionLater() {
        val c = SongClock()
        c.observe("A", "Old", 1_000, 1_000)
        c.observe("A", "New", 1_000, 50_000)           // the new song starts at 50 000; the position is still old
        assertLeft(length - 300, c.left(100_000, 1_000, 50_300))
        c.observe("A", "New", 50_300, 50_300)          // position 300 ms later
        assertLeft(length - 400, c.left(300, 50_300, 50_400))
        assertLeft(length - 2_000, c.left(2_000, 52_000, 52_000))  // and 2 s later
    }

    @Test fun positionFirstThenMetadata() {
        val c = SongClock()
        c.observe("A", "Old", 1_000, 1_000)
        c.observe("A", "Old", 50_000, 50_000)          // the old song's position 250 000, stamped under its title
        c.observe("A", "New", 50_000, 50_100)          // metadata 100 ms later: that stamp is the old song's
        assertEquals(50_100L, c.startedAtMs(50_000))
        assertLeft(length - 200, c.left(250_000, 50_000, 50_200))
    }

    @Test fun aSeekJustBeforeASkipDoesNotLetTheOldPositionThrough() {
        val c = SongClock()
        c.observe("A", "Old", 1_000, 1_000)
        c.observe("A", "Old", 49_500, 49_500)          // seek to 200 000
        c.observe("A", "New", 49_500, 50_000)          // skip 500 ms later
        assertLeft(length - 200, c.left(200_000, 49_500, 50_200))
        c.observe("A", "New", 50_300, 50_300)
        assertLeft(length - 400, c.left(300, 50_300, 50_400))
    }

    @Test fun aBlankTitleBetweenTheSameSongIsNotASong() {
        val c = SongClock()
        c.observe("A", "S", 1_000, 1_000)              // position 5 000 stamped at 1 000
        c.observe("", "", 1_000, 100_000)
        c.observe("A", "S", 1_000, 121_000)            // two minutes on, the stamp is two minutes old
        assertLeft(length - 125_000, c.left(5_000, 1_000, 121_000))
    }

    @Test fun anotherSessionAlreadyPlayingUsesItsOwnPosition() {
        val c = SongClock()
        c.observe("A", "S", 50_000, 50_000)            // A's stamp is the newer one
        c.reset()
        c.observe("B", "X", 10_000, 130_000)           // B played for 100 000 at 10 000
        assertEquals(null, c.startedAtMs(10_000))
        assertLeft(length - 220_000, c.left(100_000, 10_000, 130_000))
    }

    @Test fun reconnectingMidSongUsesThePositionAsItIs() {
        val c = SongClock()
        c.observe("A", "S", 20_000, 60_000)
        assertLeft(length - 70_000, c.left(30_000, 20_000, 60_000))
    }

    @Test fun playingAfterALongPauseUsesTheFreshPosition() {
        val c = SongClock()
        c.observe("A", "S", 1_000, 1_000)
        c.observe("A", "S", 1_000, 100_000)            // paused: the stamp stays old
        c.observe("A", "S", 181_000, 181_000)          // play, position 50 000
        assertLeft(length - 50_500, c.left(50_000, 181_000, 181_500))
    }

    @Test fun theFirstSongHasNothingToCompareWith() {
        assertEquals(null, SongClock().startedAtMs(0))
    }

    @Test fun aSecondSkipBeforeAnyNewPositionStartsAtTheLatestSkip() {
        val c = SongClock()
        c.observe("A", "One", 1_000, 1_000)
        c.observe("A", "Two", 1_000, 50_000)
        c.observe("A", "Three", 1_000, 60_000)         // skipped again, still no new position
        assertEquals(60_000L, c.startedAtMs(1_000))
        assertLeft(length - 500, c.left(200_000, 1_000, 60_500))
    }

    @Test fun anObserveWithoutAPlaybackStateLeavesTheLastStampAlone() {
        val c = SongClock()
        c.observe("A", "One", 5_000, 5_000)
        c.observe("A", "One", null, 9_000)
        c.observe("A", "Two", 5_000, 20_000)
        assertEquals(20_000L, c.startedAtMs(5_000))
    }

    @Test fun aNewerPositionCountsAsItIsHoweverOld() {
        val c = SongClock()
        c.observe("A", "One", 1_000, 1_000)
        c.observe("A", "Two", 1_000, 50_000)
        c.observe("A", "Two", 60_000, 60_000)          // a seek 10 s in to 200 000
        assertEquals(null, c.startedAtMs(60_000))
        assertLeft(length - 200_500, c.left(200_000, 60_000, 60_500))
    }
}
