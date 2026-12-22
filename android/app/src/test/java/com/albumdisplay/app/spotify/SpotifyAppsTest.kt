package com.albumdisplay.app.spotify

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class SpotifyAppsTest {
    private val id = "0123456789abcdef0123456789abcdef"

    @Test fun a_pasted_id_is_cleaned() {
        assertEquals(id, SpotifyApps.parseClientId(id))
        assertEquals(id, SpotifyApps.parseClientId("  $id\n"))
        assertEquals(id, SpotifyApps.parseClientId("0123456789abcdef 0123456789abcdef"))
        assertEquals(id, SpotifyApps.parseClientId(id.uppercase()))
    }

    @Test fun anything_else_is_refused() {
        for (bad in listOf("", "   ", id.dropLast(1), id + "0", id.dropLast(1) + "g", "https://developer.spotify.com/$id", id.dropLast(1) + "\u0663")) {
            assertNull(bad, SpotifyApps.parseClientId(bad))
        }
    }

    @Test fun only_an_own_id_is_remembered() {
        assertEquals("", SpotifyApps.toRemember(SpotifyApps.builtIn))
        assertEquals(id, SpotifyApps.toRemember(id))
    }

    @Test fun settings_line() {
        assertEquals("Spotify developer app: built-in", SpotifyApps.label(""))
        assertEquals("Spotify developer app: your own (ends cdef)", SpotifyApps.label(id))
    }
}
