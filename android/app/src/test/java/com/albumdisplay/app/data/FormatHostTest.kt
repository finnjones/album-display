package com.albumdisplay.app.data

import com.albumdisplay.app.api.DisplayApi
import java.net.InetAddress
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class FormatHostTest {
    private fun a(s: String) = InetAddress.getByName(s)

    @Test fun prefersIpv4() {
        assertEquals("10.0.0.9", formatHost(listOf(a("fe80::1"), a("10.0.0.9")), 80))
        assertEquals("10.0.0.9:8080", formatHost(listOf(a("10.0.0.9")), 8080))
    }

    @Test fun ipv6IsBracketedAndParses() {
        val h = formatHost(listOf(a("fe80::1")), 80)!!
        assertEquals("[fe80:0:0:0:0:0:0:1]", h)
        DisplayApi.baseUrl(h)
        val h2 = formatHost(listOf(a("fe80::1%1")), 81)!!
        assertEquals("[fe80:0:0:0:0:0:0:1]:81", h2)
        DisplayApi.baseUrl(h2)
    }

    @Test fun emptyGivesNull() = assertNull(formatHost(emptyList(), 80))
}
