package com.albumdisplay.app.domain

import com.albumdisplay.app.data.SeenSignal
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class SignalTextTest {
    private val now = 1_000_000_000_000L
    private val hour = 60 * 60 * 1000L

    @Test fun bandLabelsAndBars() {
        assertEquals("Good", bandLabel("good")); assertEquals(4, bandBars("good"))
        assertEquals("Fair", bandLabel("fair")); assertEquals(3, bandBars("fair"))
        assertEquals("Weak", bandLabel("weak")); assertEquals(2, bandBars("weak"))
        assertEquals("Very weak", bandLabel("very_weak")); assertEquals(1, bandBars("very_weak"))
        assertNull(bandLabel("")); assertEquals(0, bandBars(""))
        assertNull(bandLabel("odd")); assertEquals(0, bandBars("odd"))
    }

    @Test fun weakNoticeRule() {
        assertTrue(showWeakNotice("very_weak", ""))
        assertTrue(showWeakNotice("weak", "spotify_unreachable"))
        assertTrue(showWeakNotice("weak", "cover_download_failed"))
        assertFalse(showWeakNotice("weak", ""))
        assertFalse(showWeakNotice("weak", "out_of_memory"))
        assertFalse(showWeakNotice("fair", "spotify_unreachable"))
    }

    @Test fun weakWithinADayChangesTheError() {
        assertEquals(SignalMessages.UNREACHABLE_WEAK, unreachableText(SeenSignal("weak", now - 23 * hour), now))
        assertEquals(SignalMessages.UNREACHABLE_WEAK, unreachableText(SeenSignal("very_weak", now - 23 * hour), now))
    }

    @Test fun olderThanADayIsPlain() {
        assertEquals(SignalMessages.UNREACHABLE, unreachableText(SeenSignal("weak", now - 25 * hour), now))
    }

    @Test fun goodOrUnknownIsPlain() {
        assertEquals(SignalMessages.UNREACHABLE, unreachableText(SeenSignal("good", now - 60_000), now))
        assertEquals(SignalMessages.UNREACHABLE, unreachableText(null, now))
    }

    @Test fun rememberedSignalFromTheFutureIsIgnored() {
        assertEquals(SignalMessages.UNREACHABLE, unreachableText(SeenSignal("weak", now + hour), now))
    }

    @Test fun exactWording() {
        assertEquals("Reconnecting…", SignalMessages.RECONNECTING)
        assertEquals("Can't reach the display", SignalMessages.UNREACHABLE)
        assertEquals("Can't reach the display. Its Wi-Fi signal was weak when last seen.", SignalMessages.UNREACHABLE_WEAK)
        assertEquals("The display's Wi-Fi signal is weak. Covers may be slow to change.", SignalMessages.WEAK_NOTICE)
    }
}
