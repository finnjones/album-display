package com.albumdisplay.app.phonelink

import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertSame
import org.junit.Assert.assertTrue
import org.junit.Test

class WifiRouteTest {
    private data class Net(val name: String, val wifi: Boolean)

    private var networks = listOf<Net>()
    private val made = mutableListOf<String>()
    private val route = WifiRoute(
        networks = { networks },
        isWifi = { it.wifi },
        linkFor = { n -> made += n.name; WifiLink { _, _ -> throw UnsupportedOperationException(n.name) } },
    )

    @Test fun no_wifi_is_no_route() {
        assertNull(route.current())
        networks = listOf(Net("mobile", wifi = false))
        assertNull(route.current())
        assertTrue(made.isEmpty())
    }

    @Test fun wifi_counts_when_mobile_data_is_the_default() {
        // Wi-Fi without internet: Android lists mobile data first (the default), the Wi-Fi is still there.
        networks = listOf(Net("mobile", wifi = false), Net("home", wifi = true))
        assertNotNull(route.current())
        assertTrue(made == listOf("home"))
    }

    @Test fun the_link_is_made_once_per_wifi_network() {
        networks = listOf(Net("home", wifi = true))
        val first = route.current()
        assertSame(first, route.current())
        networks = listOf(Net("other", wifi = true))
        route.current()
        assertTrue(made == listOf("home", "other"))
    }
}
