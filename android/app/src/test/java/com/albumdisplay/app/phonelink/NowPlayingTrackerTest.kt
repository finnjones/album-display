package com.albumdisplay.app.phonelink

import com.albumdisplay.app.api.PhoneMessage
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class NowPlayingTrackerTest {
    private val playing = TrackSnapshot("playing", "Album", "Artist", "Song")

    @Test
    fun firstSnapshotIsSent() {
        assertEquals(PhoneMessage("playing", "Album", "Artist", "Song"), NowPlayingTracker().next(playing))
    }

    @Test
    fun repeatsAreNotSent() {
        val t = NowPlayingTracker()
        t.next(playing)
        assertNull(t.next(playing))
    }

    @Test
    fun titleOnlyChangeIsSent() {
        val t = NowPlayingTracker()
        t.next(playing)
        assertEquals("Other", t.next(playing.copy(title = "Other"))?.title)
    }

    @Test
    fun stateChangeIsSent() {
        val t = NowPlayingTracker()
        t.next(playing)
        assertEquals("paused", t.next(playing.copy(state = "paused"))?.state)
    }

    @Test
    fun goneAfterPlayingIsSentButNotTwice() {
        val t = NowPlayingTracker()
        t.next(playing)
        val gone = TrackSnapshot("gone", "", "", "")
        assertEquals("gone", t.next(gone)?.state)
        assertNull(t.next(gone))
    }

    @Test
    fun onlyRemoteChangedIsSent() {
        val t = NowPlayingTracker()
        t.next(playing)
        assertEquals(PhoneMessage("playing", "Album", "Artist", "Song", remote = true), t.next(playing.copy(remote = true)))
        assertNull(t.next(playing.copy(remote = true)))
    }
}
