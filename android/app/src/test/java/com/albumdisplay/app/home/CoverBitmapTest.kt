package com.albumdisplay.app.home

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class CoverBitmapTest {
    @Test fun rgb565White() {
        val px = rgb565ToBitmapPixels(ByteArray(8192) { 0xFF.toByte() })
        assertEquals(4096, px.size)
        assertTrue(px.all { it == 0xFFFFFFFF.toInt() })
    }

    @Test fun rgb565Red() {
        val raw = ByteArray(8192) { if (it % 2 == 0) 0x00 else 0xF8.toByte() }
        val px = rgb565ToBitmapPixels(raw)
        assertTrue(px.all { it == 0xFFFF0000.toInt() })
    }
}
