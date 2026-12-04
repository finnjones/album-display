package com.albumdisplay.app.ui.vinyl

import androidx.compose.animation.core.LinearEasing
import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.tween
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.layout.size
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.rotate
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.unit.dp
import com.albumdisplay.app.ui.theme.LocalVinyl

const val RECORD_TURN_MS = 1800

private val Disc = Color(0xFF14100D)
private val Groove = Color(0xFF2C2520)
private val Sheen = Color(0xFF3A322B)
private val Hole = Color(0xFFF3E6CC)

/** A vinyl record: near-black disc, fine grooves, orange label with a centre hole. */
@Composable
fun VinylRecord(spinning: Boolean, modifier: Modifier = Modifier) {
    val label = LocalVinyl.current.decorativeOrange
    val turning = spinning && animationsEnabled()
    val angle = if (turning) {
        val t = rememberInfiniteTransition(label = "record")
        val a by t.animateFloat(
            initialValue = 0f,
            targetValue = 360f,
            animationSpec = infiniteRepeatable(tween(RECORD_TURN_MS, easing = LinearEasing), RepeatMode.Restart),
            label = "angle",
        )
        a
    } else 0f

    Canvas(modifier.rotate(angle)) {
        val r = size.minDimension / 2f
        val c = Offset(size.width / 2f, size.height / 2f)
        drawCircle(Disc, r, c)
        // grooves between the label edge (0.36r) and the rim (0.96r)
        val rings = 9
        for (i in 0 until rings) {
            val rr = r * (0.42f + 0.54f * i / (rings - 1))
            drawCircle(
                color = if (i % 3 == 1) Sheen else Groove,
                radius = rr,
                center = c,
                style = Stroke(width = (r * 0.012f).coerceAtLeast(1f)),
            )
        }
        // a faint highlight arc so rotation is visible
        drawArc(
            color = Sheen,
            startAngle = -60f,
            sweepAngle = 40f,
            useCenter = false,
            topLeft = Offset(c.x - r * 0.7f, c.y - r * 0.7f),
            size = androidx.compose.ui.geometry.Size(r * 1.4f, r * 1.4f),
            style = Stroke(width = r * 0.05f),
        )
        drawCircle(label, r * 0.34f, c)
        drawCircle(Disc, r * 0.34f, c, style = Stroke(width = (r * 0.012f).coerceAtLeast(1f)))
        drawCircle(Hole, r * 0.06f, c)
    }
}

/** Busy indicator: a 40 dp record that always spins (when animations are on). */
@Composable
fun SpinningRecord(modifier: Modifier = Modifier) {
    VinylRecord(spinning = true, modifier = modifier.size(40.dp))
}
