package com.albumdisplay.app.domain

import com.albumdisplay.app.api.SpotifyLimit
import org.junit.Assert.assertEquals
import org.junit.Test
import java.time.Instant
import java.time.ZoneId

class SpotifyLimitTextTest {
    private val utc = ZoneId.of("UTC")
    private val now = Instant.parse("2026-12-21T10:00:00Z").toEpochMilli() // a Monday

    private fun held(holdS: Long, reason: String = "quota") =
        SpotifyLimit(mode = "held", holdS = holdS, lastReason = reason, lastRetryAfterS = holdS)

    @Test fun otherErrorsStayAsTheyWere() {
        assertEquals("Display error: spotify_unreachable", displayErrorText("spotify_unreachable", held(60), now, utc))
        // Older firmware sends no limit block: the raw code, as before.
        assertEquals("Display error: spotify_rate_limited", displayErrorText("spotify_rate_limited", null, now, utc))
    }

    @Test fun dailyLimitSaysWhenTheCoverUpdatesAgain() {
        assertEquals(
            "Spotify asked the display to wait (its daily limit). The cover will update again from about 14:58.",
            displayErrorText("spotify_rate_limited", held(4 * 3600 + 58 * 60), now, utc),
        )
    }

    @Test fun shortTermLimit() {
        assertEquals(
            "Spotify asked the display to wait (its short-term limit). The cover will update again from about 10:00.",
            displayErrorText("spotify_rate_limited", held(6, "rate"), now, utc),
        )
    }

    @Test fun tomorrowAndLater() {
        assertEquals(
            "Spotify asked the display to wait (its daily limit). The cover will update again from about tomorrow 06:00.",
            displayErrorText("spotify_rate_limited", held(20 * 3600), now, utc),
        )
        assertEquals(
            "Spotify asked the display to wait (its daily limit). The cover will update again from about Thu 24 Dec 10:00.",
            displayErrorText("spotify_rate_limited", held(3 * 24 * 3600), now, utc),
        )
    }

    @Test fun waitOverButNotYetCheckedAgain() {
        assertEquals(
            "Spotify limited the display's checks (its daily limit). Checking again.",
            displayErrorText("spotify_rate_limited", SpotifyLimit(mode = "ramp", lastReason = "quota"), now, utc),
        )
        assertEquals(
            "Spotify limited the display's checks. Checking again.",
            displayErrorText("spotify_rate_limited", SpotifyLimit(mode = "held", holdS = 0), now, utc),
        )
    }
}
