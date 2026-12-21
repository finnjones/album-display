package com.albumdisplay.app.phonelink

import android.graphics.Bitmap
import java.io.ByteArrayOutputStream

const val COVER_MAX_BYTES = 20_480
const val COVER_FIRST_SIDE = 300
const val COVER_SECOND_SIDE = 200
val COVER_QUALITIES = intArrayOf(92, 86, 80, 74)

/** First JPEG that fits [COVER_MAX_BYTES]: 300 px (never upscaled) at 92..74, then 200 px; else null. */
fun pickCoverJpeg(srcLongSide: Int, encode: (side: Int, quality: Int) -> ByteArray): ByteArray? {
    if (srcLongSide <= 0) return null
    val first = minOf(COVER_FIRST_SIDE, srcLongSide)
    val second = minOf(COVER_SECOND_SIDE, srcLongSide)
    val sides = if (second < first) listOf(first, second) else listOf(first)
    for (side in sides) {
        for (q in COVER_QUALITIES) {
            val bytes = encode(side, q)
            if (bytes.size <= COVER_MAX_BYTES) return bytes
        }
    }
    return null
}

/** Android's JPEG encoder writes baseline JPEG, which is all the display accepts. */
fun encodeCover(bitmap: Bitmap): ByteArray? = try {
    val longSide = maxOf(bitmap.width, bitmap.height)
    pickCoverJpeg(longSide) { side, quality ->
        val scaled = if (side >= longSide) bitmap else {
            val w = maxOf(1, Math.round(bitmap.width.toFloat() * side / longSide))
            val h = maxOf(1, Math.round(bitmap.height.toFloat() * side / longSide))
            Bitmap.createScaledBitmap(bitmap, w, h, true)
        }
        try {
            val out = ByteArrayOutputStream()
            scaled.compress(Bitmap.CompressFormat.JPEG, quality, out)
            out.toByteArray()
        } finally {
            if (scaled !== bitmap) scaled.recycle()
        }
    }
} catch (e: Exception) {
    null
}
