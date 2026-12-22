package com.albumdisplay.app.phonelink

import kotlinx.coroutines.runBlocking
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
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

    @Test fun aStoreThatFailsToBuildDoesNotThrowAndAsksForNothing() {
        var asked = false
        runBlocking {
            ListenerReconnect.checkWith(
                phoneLinkOn = { throw IllegalStateException("the graph did not build") },
                granted = { true },
                rebind = { asked = true },
            )
        }
        assertFalse(asked)
    }

    @Test fun asksForTheListenerWhenWanted() {
        var asked = false
        runBlocking { ListenerReconnect.checkWith(phoneLinkOn = { true }, granted = { true }, rebind = { asked = true }) }
        assertTrue(asked)
    }
}
