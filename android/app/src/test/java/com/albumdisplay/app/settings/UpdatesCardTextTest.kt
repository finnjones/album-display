package com.albumdisplay.app.settings

import org.junit.Assert.assertEquals
import org.junit.Test

class UpdatesCardTextTest {
    private val now = 100_000_000L
    private fun ago(seconds: Long) = timeAgo(now - seconds * 1000, now)

    @Test fun timeAgoBoundaries() {
        assertEquals("just now", ago(0))
        assertEquals("just now", ago(59))
        assertEquals("1 minute ago", ago(60))
        assertEquals("2 minutes ago", ago(120))
        assertEquals("59 minutes ago", ago(59 * 60))
        assertEquals("1 hour ago", ago(60 * 60))
        assertEquals("2 hours ago", ago(2 * 3600))
    }

    @Test fun timeAgoNullAndClockSkew() {
        assertEquals("Not checked yet", timeAgo(null, now))
        assertEquals("just now", timeAgo(now + 5_000, now))
    }

    @Test fun checkedLine() {
        assertEquals("Checked 2 minutes ago", checkedText(now - 120_000, now))
        assertEquals("Not checked yet", checkedText(null, now))
    }

    @Test fun percentRoundsDown() {
        assertEquals("43%", percent(0.43f))
        assertEquals("0%", percent(0f))
        assertEquals("99%", percent(0.999f))
        assertEquals("100%", percent(1f))
    }
}
