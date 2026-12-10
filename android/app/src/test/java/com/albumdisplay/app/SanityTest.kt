package com.albumdisplay.app

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertTrue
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
        // A floor, not an exact value, so a release bump needs no test edit (release 1 was versionCode 2).
        assertTrue(BuildConfig.VERSION_CODE >= 2)
    }

    @Test
    fun buildConfigHasClientIdField() {
        // Empty when local.properties has no SPOTIFY_CLIENT_ID; the field itself must exist.
        assertNotNull(BuildConfig.SPOTIFY_CLIENT_ID)
    }
}
