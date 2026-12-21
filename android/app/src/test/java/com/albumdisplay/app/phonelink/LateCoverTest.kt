package com.albumdisplay.app.phonelink

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class LateCoverTest {
    private var now = 1_000_000L
    private val late = LateCover { now }
    private val x = LateCover.Wanted("X", "Artist")

    @Test fun art_is_usable_only_while_the_session_shows_the_messages_album() {
        assertTrue(LateCover.usable("X", "X", hasArt = true))
        assertFalse(LateCover.usable("X", "W", hasArt = true)) // still the old album's art
        assertFalse(LateCover.usable("X", "X", hasArt = false))
        assertFalse(LateCover.usable("X", null, hasArt = true))
    }

    @Test fun missing_art_is_sent_once_when_it_arrives_for_that_album() {
        late.messageSent("X")
        late.missing("X", "Artist")
        assertNull(late.artArrived("X", hasArt = false)) // text changed, art not yet
        assertNull(late.artArrived("W", hasArt = true)) // the old album's art
        assertEquals(x, late.artArrived("X", hasArt = true))
        assertNull(late.artArrived("X", hasArt = true)) // once
    }

    @Test fun a_message_for_another_album_forgets_it() {
        late.messageSent("X")
        late.missing("X", "Artist")
        late.messageSent("Y")
        assertNull(late.artArrived("X", hasArt = true))
    }

    @Test fun another_message_for_the_same_album_keeps_it() {
        late.messageSent("X")
        late.missing("X", "Artist")
        late.messageSent("X") // e.g. paused
        assertEquals(x, late.artArrived("X", hasArt = true))
    }

    @Test fun switching_off_forgets_it() {
        late.messageSent("X")
        late.missing("X", "Artist")
        late.clear()
        assertNull(late.artArrived("X", hasArt = true))
    }

    @Test fun it_is_forgotten_after_10_minutes() {
        late.messageSent("X")
        late.missing("X", "Artist")
        now += 599_999
        assertEquals(x, late.artArrived("X", hasArt = true))
        late.missing("X", "Artist")
        now += 600_000
        assertNull(late.artArrived("X", hasArt = true))
        now += 1
        assertNull(late.artArrived("X", hasArt = true)) // gone for good, not just skipped
    }

    @Test fun a_display_answer_for_an_album_the_phone_has_left_is_ignored() {
        late.messageSent("X")
        late.messageSent("Y") // the phone moved on before the display's answer for X came back
        late.missing("X", "Artist")
        assertNull(late.artArrived("X", hasArt = true))
    }
}
