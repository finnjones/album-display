package com.albumdisplay.app.phonelink

import org.junit.Assert.assertEquals
import org.junit.Test

class ListenerReconnectTest {
    @Test fun wantedOnlyWhenOnGrantedAndDisconnected() {
        for (on in listOf(false, true)) for (granted in listOf(false, true)) for (connected in listOf(false, true)) {
            assertEquals(
                "on=$on granted=$granted connected=$connected",
                on && granted && !connected,
                ListenerReconnect.wanted(on, granted, connected),
            )
        }
    }
}
