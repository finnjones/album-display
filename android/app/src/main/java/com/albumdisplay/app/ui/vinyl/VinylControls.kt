package com.albumdisplay.app.ui.vinyl

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.Slider
import androidx.compose.ui.draw.shadow
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextFieldDefaults
import androidx.compose.material3.Surface
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchColors
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.TextFieldColors
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.albumdisplay.app.ui.theme.LocalVinyl

/** Shared controls for the Vinyl lounge look: pill buttons, the switch row and the 20 dp card. */

@Composable
fun actionText(): TextStyle =
    MaterialTheme.typography.labelLarge.copy(fontSize = 16.sp, fontWeight = FontWeight.Bold)

@Composable
fun PrimaryPill(text: String, onClick: () -> Unit, enabled: Boolean = true) {
    Button(onClick, Modifier.fillMaxWidth().heightIn(min = 56.dp), enabled = enabled) {
        Text(text, style = actionText())
    }
}

/** A secondary full-width pill: outlined in teal (meets 3:1 as a boundary and 4.5:1 as text). */
@Composable
fun OutlinePill(text: String, onClick: () -> Unit, enabled: Boolean = true) {
    val teal = LocalVinyl.current.teal
    OutlinedButton(
        onClick,
        Modifier.fillMaxWidth().heightIn(min = 56.dp),
        enabled = enabled,
        border = BorderStroke(1.5.dp, if (enabled) teal else teal.copy(alpha = 0.38f)),
        colors = ButtonDefaults.outlinedButtonColors(contentColor = teal),
    ) { Text(text, style = actionText()) }
}

/** A destructive full-width pill: outlined and lettered in the Error colour. */
@Composable
fun DestructivePill(text: String, onClick: () -> Unit, enabled: Boolean = true) {
    val error = MaterialTheme.colorScheme.error
    OutlinedButton(
        onClick,
        Modifier.fillMaxWidth().heightIn(min = 56.dp),
        enabled = enabled,
        border = BorderStroke(1.5.dp, if (enabled) error else error.copy(alpha = 0.38f)),
        colors = ButtonDefaults.outlinedButtonColors(contentColor = error),
    ) { Text(text, style = actionText()) }
}

/** A text-only action. [color] is teal or secondary text: never primary, which is under 4.5:1 on the background. */
@Composable
fun QuietAction(text: String, onClick: () -> Unit, color: Color) {
    TextButton(
        onClick,
        Modifier.fillMaxWidth().heightIn(min = 48.dp),
        colors = ButtonDefaults.textButtonColors(contentColor = color),
    ) { Text(text, style = actionText()) }
}

/** A switch whose off state is outlined in secondary text: the pale Track colour alone would be under 3:1. */
/** Field outlines in secondary text (Track would be under 3:1); focused in the text colour. */
@Composable
fun vinylFieldColors(): TextFieldColors {
    val c = MaterialTheme.colorScheme
    return OutlinedTextFieldDefaults.colors(
        focusedBorderColor = c.onSurface,
        unfocusedBorderColor = c.onSurfaceVariant,
        focusedLabelColor = c.onSurface,
        unfocusedLabelColor = c.onSurfaceVariant,
        cursorColor = c.primary,
        focusedSupportingTextColor = c.onSurfaceVariant,
        unfocusedSupportingTextColor = c.onSurfaceVariant,
    )
}

@Composable
private fun vinylSwitchColors(): SwitchColors {
    val c = MaterialTheme.colorScheme
    return SwitchDefaults.colors(
        checkedTrackColor = c.primary,
        checkedThumbColor = c.onPrimary,
        checkedBorderColor = c.primary,
        uncheckedTrackColor = Color.Transparent,
        uncheckedThumbColor = c.onSurfaceVariant,
        uncheckedBorderColor = c.onSurfaceVariant,
    )
}

@Composable
fun SwitchRow(label: String, checked: Boolean, onChange: (Boolean) -> Unit) {
    Row(Modifier.fillMaxWidth().heightIn(min = 48.dp), verticalAlignment = Alignment.CenterVertically) {
        Text(label, style = MaterialTheme.typography.titleMedium, modifier = Modifier.weight(1f))
        Switch(checked, onChange, colors = vinylSwitchColors())
    }
}

/** The 20 dp rounded card on the surface-container colour. */
@Composable
fun VinylCard(
    modifier: Modifier = Modifier,
    spacing: androidx.compose.ui.unit.Dp = 14.dp,
    content: @Composable ColumnScope.() -> Unit,
) {
    Surface(modifier.fillMaxWidth(), color = MaterialTheme.colorScheme.surfaceContainer, shape = RoundedCornerShape(20.dp)) {
        Column(Modifier.padding(20.dp), verticalArrangement = Arrangement.spacedBy(spacing), content = content)
    }
}

private val ThumbSize = 28.dp
private val TrackHeight = 14.dp

/** A chunky mustard slider (the home screen's, shared) with a brown knob. The knob marks the control, so the pale track is only decoration. */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun VinylSlider(value: Int, range: IntRange, description: String, onDrag: (Int) -> Unit, onRelease: () -> Unit) {
    val knob = MaterialTheme.colorScheme.onSurface
    val ring = MaterialTheme.colorScheme.surfaceContainer
    val fill = LocalVinyl.current.mustard
    val rest = LocalVinyl.current.track
    Slider(
        modifier = Modifier.semantics { contentDescription = description },
        value = value.toFloat(),
        onValueChange = { onDrag(it.toInt()) },
        onValueChangeFinished = onRelease,
        valueRange = range.first.toFloat()..range.last.toFloat(),
        thumb = {
            Box(
                Modifier
                    .size(ThumbSize)
                    .shadow(3.dp, CircleShape)
                    .background(knob, CircleShape)
                    .border(3.dp, ring, CircleShape),
            )
        },
        track = { state ->
            val span = state.valueRange
            val fraction = ((state.value - span.start) / (span.endInclusive - span.start)).coerceIn(0f, 1f)
            ChunkyTrack(fraction, fill, rest)
        },
    )
}

@Composable
private fun ChunkyTrack(fraction: Float, fill: Color, rest: Color) {
    Canvas(Modifier.fillMaxWidth().height(TrackHeight)) {
        val r = CornerRadius(size.height / 2f)
        drawRoundRect(rest, cornerRadius = r)
        // the slider moves the knob's centre between half a knob from each end
        val half = ThumbSize.toPx() / 2f
        val end = half + fraction * (size.width - 2 * half)
        drawRoundRect(fill, size = Size(end.coerceAtLeast(size.height), size.height), cornerRadius = r)
    }
}
