package com.albumdisplay.app.setup

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Test

class SetupQrTest {
    @Test fun parsesOurCode() = assertEquals(
        SetupCodes("AlbumDisplay-4254", "code1234", "pass567890"),
        parseSetupQr("AD1;4254;code1234;pass567890"),
    )

    @Test fun upperCasesSuffix() =
        assertEquals("AlbumDisplay-3F2A", parseSetupQr("AD1;3f2a;c;p")!!.networkName)

    @Test fun rejectsOtherCodes() {
        listOf(
            "", "https://example.com", "AD2;4254;c;p", "AD1;4254;c", "AD1;4254;c;p;x",
            "AD1;42;c;p", "AD1;42G4;c;p", "AD1;4254;;p", "AD1;4254;c;",
        ).forEach { assertNull(it, parseSetupQr(it)) }
    }

    @Test fun toStringHidesCodes() {
        val s = parseSetupQr("AD1;4254;code1234;pass567890").toString()
        assertFalse(s.contains("code1234"))
        assertFalse(s.contains("pass567890"))
    }
}
