package com.albumdisplay.app.phonelink

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class CoverJpegTest {
    private fun bytes(n: Int) = ByteArray(n)

    @Test
    fun firstTryIs300At92() {
        val calls = mutableListOf<Pair<Int, Int>>()
        pickCoverJpeg(640) { s, q -> calls += s to q; bytes(100) }
        assertEquals(listOf(300 to 92), calls)
    }

    @Test
    fun stepsQualityDownUntilItFits() {
        val r = pickCoverJpeg(640) { _, q -> bytes(if (q == 92) 25_000 else if (q == 86) 19_000 else 1) }
        assertEquals(19_000, r!!.size)
    }

    @Test
    fun exactLimitFits() {
        assertEquals(20_480, pickCoverJpeg(640) { _, _ -> bytes(20_480) }!!.size)
    }

    @Test
    fun fallsBackTo200WhenNothingFitsAt300() {
        val calls = mutableListOf<Pair<Int, Int>>()
        val r = pickCoverJpeg(640) { s, q -> calls += s to q; bytes(if (s == 200 && q == 74) 100 else 30_000) }
        assertEquals(100, r!!.size)
        assertEquals(
            listOf(300 to 92, 300 to 86, 300 to 80, 300 to 74, 200 to 92, 200 to 86, 200 to 80, 200 to 74), calls
        )
    }

    @Test
    fun anEmptyResultIsSkipped() {
        // compress() said false: nothing was written, so it does not "fit"; the next quality step is tried.
        val calls = mutableListOf<Pair<Int, Int>>()
        val r = pickCoverJpeg(640) { s, q -> calls += s to q; bytes(if (q == 92) 0 else 500) }
        assertEquals(500, r!!.size)
        assertEquals(listOf(300 to 92, 300 to 86), calls)
    }

    @Test
    fun alwaysEmptyIsNull() {
        assertNull(pickCoverJpeg(640) { _, _ -> bytes(0) })
    }

    @Test
    fun allTooBigIsNull() {
        assertNull(pickCoverJpeg(640) { _, _ -> bytes(30_000) })
    }

    @Test
    fun smallSourceIsNeverUpscaled() {
        val sides = mutableListOf<Int>()
        pickCoverJpeg(120) { s, _ -> sides += s; bytes(100) }
        assertEquals(listOf(120), sides)
    }

    @Test
    fun smallSourceNeverRetriesAtTheSameSide() {
        val sides = mutableListOf<Int>()
        assertNull(pickCoverJpeg(120) { s, _ -> sides += s; bytes(30_000) })
        assertTrue(sides.all { it == 120 } && sides.size == 4)
    }

    @Test
    fun source250TriesOnly200Second() {
        val sides = mutableListOf<Int>()
        pickCoverJpeg(250) { s, _ -> sides += s; bytes(30_000) }
        assertEquals(listOf(250, 250, 250, 250, 200, 200, 200, 200), sides)
    }

    @Test
    fun noSourceSizeMeansNoEncoding() {
        var called = false
        assertNull(pickCoverJpeg(0) { _, _ -> called = true; bytes(1) })
        assertTrue(!called)
    }
}
