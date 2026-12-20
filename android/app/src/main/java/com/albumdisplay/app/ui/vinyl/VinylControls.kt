package com.albumdisplay.app.ui.vinyl

import androidx.compose.foundation.BorderStroke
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
import androidx.compose.material3.Surface
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchColors
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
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
