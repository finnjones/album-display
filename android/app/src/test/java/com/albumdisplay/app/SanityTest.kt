package com.albumdisplay.app

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Test

class SanityTest {
    @Test
    fun applicationIdIsExpected() {
        // The debug variant carries ".debug" so it installs next to the release app.
        assertEquals("com.albumdisplay.app.debug", BuildConfig.APPLICATION_ID)
    }

    @Test
    fun updateRepoAndVersionAreExpected() {
        assertEquals("finnjones/album-display", BuildConfig.UPDATE_REPO)
        assertEquals(2, BuildConfig.VERSION_CODE)
    }

    @Test
    fun buildConfigHasClientIdField() {
        // Empty when local.properties has no SPOTIFY_CLIENT_ID; the field itself must exist.
        assertNotNull(BuildConfig.SPOTIFY_CLIENT_ID)
    }
}
