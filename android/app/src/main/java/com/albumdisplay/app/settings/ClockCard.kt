package com.albumdisplay.app.settings

import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.selection.selectableGroup
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.FilterQuality
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.res.imageResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import com.albumdisplay.app.R
import com.albumdisplay.app.ui.vinyl.SwitchRow
import com.albumdisplay.app.ui.vinyl.VinylCard
import com.albumdisplay.app.ui.vinyl.VinylSlider

object ClockText {
    const val TITLE = "Clock"
    const val IDLE = "Show when nothing is playing"
    const val WAIT = "How long to wait first"
    const val OFF = "Show when the display is off"
    const val BODY = "Changes to the clock's look show on the display for a few seconds."
    const val BRIGHTNESS = "Brightness when off"
    const val HOUR24 = "24-hour time"
    val FACES = listOf("flip" to "Flip", "record" to "Long player", "tape" to "Mixtape", "hifi" to "Hi-fi", "sunset" to "Sunset")
}

private fun thumbnail(face: String): Int = when (face) {
    "flip" -> R.drawable.clock_flip
    "record" -> R.drawable.clock_record
    "tape" -> R.drawable.clock_tape
    "hifi" -> R.drawable.clock_hifi
    else -> R.drawable.clock_sunset
}

/** The Clock section of Settings. A pure function of its parameters. The idle rows need display firmware that has them. */
@Composable
fun ClockCard(
    ui: ClockUi,
    onEnabled: (Boolean) -> Unit,
    onFace: (String) -> Unit,
    onBrightnessDrag: (Int) -> Unit,
    onBrightnessRelease: () -> Unit,
    onHour24: (Boolean) -> Unit,
    onIdleEnabled: (Boolean) -> Unit,
    onIdleMinutes: (Int) -> Unit,
) {
    VinylCard(spacing = 10.dp) {
        Text(ClockText.TITLE, style = MaterialTheme.typography.titleLarge)
        ui.idle?.let { idle ->
            SwitchRow(ClockText.IDLE, idle.enabled, onIdleEnabled)
            if (idle.enabled) {
                Text(ClockText.WAIT, style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
                Row(Modifier.fillMaxWidth().selectableGroup(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    IDLE_MINUTES.forEach { m -> MinutesTile(m, m == idle.minutes, Modifier.weight(1f)) { onIdleMinutes(m) } }
                }
            }
        }
        SwitchRow(ClockText.OFF, ui.enabled, onEnabled)
        Text(ClockText.BODY, style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
        Row(
            Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()).selectableGroup(),
            horizontalArrangement = Arrangement.spacedBy(12.dp),
        ) {
            ClockText.FACES.forEach { (wire, name) -> FaceTile(wire, name, wire == ui.face) { onFace(wire) } }
        }
        Row(Modifier.fillMaxWidth().padding(top = 4.dp), verticalAlignment = Alignment.CenterVertically) {
            Text(ClockText.BRIGHTNESS, style = MaterialTheme.typography.titleMedium, modifier = Modifier.weight(1f))
            Text(
                "${ui.brightness}%",
                style = MaterialTheme.typography.labelLarge.copy(fontWeight = FontWeight.Bold),
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
        }
        VinylSlider(ui.brightness, CLOCK_BRIGHTNESS_MIN..CLOCK_BRIGHTNESS_MAX, ClockText.BRIGHTNESS, onBrightnessDrag, onBrightnessRelease)
        SwitchRow(ClockText.HOUR24, ui.hour24, onHour24)
        ui.error?.let { Text(it, style = MaterialTheme.typography.bodyLarge, color = MaterialTheme.colorScheme.error) }
    }
}

/** One wait, as a pill: the chosen one is filled, the others outlined. */
@Composable
private fun MinutesTile(minutes: Int, selected: Boolean, modifier: Modifier, onClick: () -> Unit) {
    val c = MaterialTheme.colorScheme
    Box(
        modifier
            .heightIn(min = 48.dp)
            .clip(CircleShape)
            .then(if (selected) Modifier.background(c.primary) else Modifier.border(1.5.dp, c.onSurfaceVariant, CircleShape))
            .selectable(selected = selected, role = Role.RadioButton, onClick = onClick),
        contentAlignment = Alignment.Center,
    ) {
        Text(
            "$minutes min",
            style = MaterialTheme.typography.labelLarge.copy(fontWeight = FontWeight.Bold),
            color = if (selected) c.onPrimary else c.onSurface,
            maxLines = 1,
        )
    }
}

/** One face: its 72 dp thumbnail (pixel art, so unsmoothed) with the name under it; the chosen one is ringed. */
@Composable
private fun FaceTile(face: String, name: String, selected: Boolean, onClick: () -> Unit) {
    val shape = RoundedCornerShape(8.dp)
    Column(
        Modifier
            .widthIn(min = 80.dp)
            .heightIn(min = 48.dp)
            .clip(shape)
            .selectable(selected = selected, role = Role.RadioButton, onClick = onClick)
            .semantics(mergeDescendants = true) { contentDescription = name }
            .padding(4.dp),
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.spacedBy(4.dp),
    ) {
        Image(
            ImageBitmap.imageResource(thumbnail(face)),
            contentDescription = null,
            modifier = Modifier
                .size(72.dp)
                .clip(shape)
                .then(if (selected) Modifier.border(3.dp, MaterialTheme.colorScheme.primary, shape) else Modifier),
            filterQuality = FilterQuality.None,
        )
        Text(
            name,
            style = MaterialTheme.typography.bodyMedium,
            textAlign = TextAlign.Center,
            modifier = Modifier.clearAndSetSemantics { },
        )
    }
}
