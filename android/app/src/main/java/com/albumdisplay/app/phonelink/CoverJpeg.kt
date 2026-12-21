package com.albumdisplay.app.phonelink

import android.graphics.Bitmap
import java.io.ByteArrayOutputStream

/** The display accepts up to 20,480 bytes but needs the picture plus 8 KB free in one piece; this fits on a bad day. */
const val COVER_MAX_BYTES = 8_192

/** Twice the panel's 64 px: the display halves it exactly while decoding, which keeps full colour detail. */
const val COVER_FIRST_SIDE = 128
const val COVER_SECOND_SIDE = 64
val COVER_QUALITIES = intArrayOf(92, 86, 80, 74)

/**
 * First JPEG that fits [COVER_MAX_BYTES]: 128 px (never upscaled) at 92..74, then 64 px; else null. An empty result
 * (the encoder failed) never fits: the next step is tried.
 */
fun pickCoverJpeg(srcLongSide: Int, encode: (side: Int, quality: Int) -> ByteArray): ByteArray? {
    if (srcLongSide <= 0) return null
    val first = minOf(COVER_FIRST_SIDE, srcLongSide)
    val second = minOf(COVER_SECOND_SIDE, srcLongSide)
    val sides = if (second < first) listOf(first, second) else listOf(first)
    for (side in sides) {
        for (q in COVER_QUALITIES) {
            val bytes = encode(side, q)
            if (bytes.isNotEmpty() && bytes.size <= COVER_MAX_BYTES) return bytes
        }
    }
    return null
}

/**
 * The long sides to scale through from [from] down to [to]: halved while that stays at or above [to], then [to]. One
 * big bilinear step would skip source pixels and make the small picture jagged.
 */
fun downscaleSides(from: Int, to: Int): List<Int> {
    val sides = mutableListOf<Int>()
    var side = from
    while (side / 2 >= to) {
        side /= 2
        sides += side
    }
    if (side > to) sides += to
    return sides
}

/** [src] with its long side at [side]; [src] itself when it is no larger. Never recycles [src]. */
private fun scaledTo(src: Bitmap, side: Int): Bitmap {
    val longSide = maxOf(src.width, src.height)
    var current = src
    for (s in downscaleSides(longSide, side)) {
        val w = maxOf(1, Math.round(src.width.toFloat() * s / longSide))
        val h = maxOf(1, Math.round(src.height.toFloat() * s / longSide))
        val next = Bitmap.createScaledBitmap(current, w, h, true)
        if (current !== src && current !== next) current.recycle()
        current = next
    }
    return current
}

/**
 * Android's JPEG encoder writes baseline JPEG, which is all the display accepts. Null when nothing fits or anything
 * fails, running out of memory included: the phone link must never take the app down over a picture.
 */
fun encodeCover(bitmap: Bitmap): ByteArray? = try {
    val longSide = maxOf(bitmap.width, bitmap.height)
    pickCoverJpeg(longSide) { side, quality ->
        val scaled = scaledTo(bitmap, side)
        try {
            val out = ByteArrayOutputStream()
            if (scaled.compress(Bitmap.CompressFormat.JPEG, quality, out)) out.toByteArray() else ByteArray(0)
        } finally {
            if (scaled !== bitmap) scaled.recycle()
        }
    }
} catch (e: Exception) {
    null
} catch (e: OutOfMemoryError) {
    null
}
