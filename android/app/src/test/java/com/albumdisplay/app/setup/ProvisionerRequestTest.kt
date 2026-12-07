package com.albumdisplay.app.setup

import org.junit.Assert.assertTrue
import org.junit.Test

class ProvisionerRequestTest {
    @Test fun deviceKeyRequestIsNotEmpty() = assertTrue(DEVICE_KEY_REQUEST.isNotEmpty())
}
