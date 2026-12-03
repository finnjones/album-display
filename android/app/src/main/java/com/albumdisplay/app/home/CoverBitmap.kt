package com.albumdisplay.app.home

import com.albumdisplay.app.api.DisplayApi

/** 64x64 little-endian RGB565 bytes to ARGB ints (bit replication). One decoder, shared with [DisplayApi.cover]. */
fun rgb565ToBitmapPixels(raw: ByteArray): IntArray = DisplayApi.rgb565LeToArgb(raw)
