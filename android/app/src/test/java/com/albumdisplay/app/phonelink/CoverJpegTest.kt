package com.albumdisplay.app.phonelink

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class CoverJpegTest {
    private fun bytes(n: Int) = ByteArray(n)

    @Test
    fun firstTryIs128At92() {
        val calls = mutableListOf<Pair<Int, Int>>()
        pickCoverJpeg(640) { s, q -> calls += s to q; bytes(100) }
        assertEquals(listOf(128 to 92), calls)
    }

    @Test
    fun stepsQualityDownUntilItFits() {
        val r = pickCoverJpeg(640) { _, q -> bytes(if (q == 92) 9_000 else if (q == 86) 7_000 else 1) }
        assertEquals(7_000, r!!.size)
    }

    @Test
    fun exactLimitFits() {
        assertEquals(8_192, pickCoverJpeg(640) { _, _ -> bytes(8_192) }!!.size)
    }

    @Test
    fun fallsBackTo64WhenNothingFitsAt128() {
        val calls = mutableListOf<Pair<Int, Int>>()
        val r = pickCoverJpeg(640) { s, q -> calls += s to q; bytes(if (s == 64 && q == 74) 100 else 30_000) }
        assertEquals(100, r!!.size)
        assertEquals(
            listOf(128 to 92, 128 to 86, 128 to 80, 128 to 74, 64 to 92, 64 to 86, 64 to 80, 64 to 74), calls
        )
    }

    @Test
    fun anEmptyResultIsSkipped() {
        // compress() said false: nothing was written, so it does not "fit"; the next quality step is tried.
        val calls = mutableListOf<Pair<Int, Int>>()
        val r = pickCoverJpeg(640) { s, q -> calls += s to q; bytes(if (q == 92) 0 else 500) }
        assertEquals(500, r!!.size)
        assertEquals(listOf(128 to 92, 128 to 86), calls)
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
        pickCoverJpeg(60) { s, _ -> sides += s; bytes(100) }
        assertEquals(listOf(60), sides)
    }

    @Test
    fun smallSourceNeverRetriesAtTheSameSide() {
        val sides = mutableListOf<Int>()
        assertNull(pickCoverJpeg(60) { s, _ -> sides += s; bytes(30_000) })
        assertTrue(sides.all { it == 60 } && sides.size == 4)
    }

    @Test
    fun source100TriesOnly64Second() {
        val sides = mutableListOf<Int>()
        pickCoverJpeg(100) { s, _ -> sides += s; bytes(30_000) }
        assertEquals(listOf(100, 100, 100, 100, 64, 64, 64, 64), sides)
    }

    @Test
    fun scalesDownInHalvesThenTheRest() {
        assertEquals(listOf(320, 160, 128), downscaleSides(640, 128))
        assertEquals(listOf(150, 128), downscaleSides(300, 128))
        assertEquals(listOf(128), downscaleSides(256, 128))
        assertEquals(listOf(128), downscaleSides(200, 128))
        assertEquals(emptyList<Int>(), downscaleSides(128, 128))
        assertEquals(emptyList<Int>(), downscaleSides(60, 64))
    }

    @Test
    fun noSourceSizeMeansNoEncoding() {
        var called = false
        assertNull(pickCoverJpeg(0) { _, _ -> called = true; bytes(1) })
        assertTrue(!called)
    }
}
