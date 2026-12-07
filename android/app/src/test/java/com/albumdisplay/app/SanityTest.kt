package com.albumdisplay.app

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Test

class SanityTest {
    @Test
    fun applicationIdIsExpected() {
        assertEquals("com.albumdisplay.app", BuildConfig.APPLICATION_ID)
    }

    @Test
    fun buildConfigHasClientIdField() {
        // Empty when local.properties has no SPOTIFY_CLIENT_ID; the field itself must exist.
        assertNotNull(BuildConfig.SPOTIFY_CLIENT_ID)
    }
}
