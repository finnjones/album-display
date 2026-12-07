package com.albumdisplay.app.ui.vinyl

import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.unit.dp

/**
 * A thin edge round a [VinylRecord], so the near-black disc still reads on the dark background.
 * Pass the theme's Track colour (`LocalVinyl.current.track`).
 */
fun Modifier.recordRim(color: Color): Modifier =
    drawBehind { drawCircle(color, radius = size.minDimension / 2f + 2.dp.toPx()) }
