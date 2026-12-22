package com.albumdisplay.app.spotify

import org.junit.Assert.assertEquals
import org.junit.Test

class SignInResultTest {
    @Test fun okToStringDoesNotLeakToken() {
        assertEquals("SignInResult.Ok(<redacted>)", SignInResult.Ok("secret", "cid").toString())
    }
}
