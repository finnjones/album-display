package com.albumdisplay.app.schedule

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.foundation.BorderStroke
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Surface
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchColors
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.TimePicker
import androidx.compose.material3.rememberTimePickerState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import com.albumdisplay.app.ui.theme.LocalVinyl
import com.albumdisplay.app.ui.vinyl.PrimaryPill
import com.albumdisplay.app.ui.vinyl.SpinningRecord
import com.albumdisplay.app.ui.vinyl.StripeBand
import com.albumdisplay.app.ui.vinyl.VinylCard
import com.albumdisplay.app.ui.vinyl.actionText
import java.time.LocalTime

@Composable
fun ScheduleScreen(vm: ScheduleViewModel, onDone: () -> Unit) {
    val ui by vm.ui.collectAsStateWithLifecycle()
    LaunchedEffect(ui.saved) { if (ui.saved) onDone() }
    ScheduleContent(
        ui,
        onRetry = vm::load,
        onEnabled = vm::setEnabled,
        onEveryday = { off, on -> vm.setEveryday(off, on) },
        onWeekend = { vm.setWeekend(it) },
        onSave = vm::save,
    )
}

@Composable
fun ScheduleContent(
    ui: ScheduleUi,
    onRetry: () -> Unit,
    onEnabled: (Boolean) -> Unit,
    onEveryday: (LocalTime, LocalTime) -> Unit,
    onWeekend: (Pair<LocalTime, LocalTime>?) -> Unit,
    onSave: () -> Unit,
) {
    Surface(Modifier.fillMaxSize(), color = MaterialTheme.colorScheme.background) {
        Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState())) {
            StripeBand()
            Column(
                Modifier.fillMaxWidth().padding(start = 24.dp, end = 24.dp, top = 20.dp, bottom = 32.dp),
                verticalArrangement = Arrangement.spacedBy(20.dp),
            ) {
                Text("Schedule", style = MaterialTheme.typography.headlineMedium)
                ui.error?.let { Text(it, style = MaterialTheme.typography.bodyLarge, color = MaterialTheme.colorScheme.error) }
                if (!ui.loaded) {
                    if (ui.busy) {
                        Box(Modifier.fillMaxWidth().padding(vertical = 96.dp), contentAlignment = Alignment.Center) {
                            SpinningRecord(Modifier.size(96.dp))
                        }
                    } else {
                        PrimaryPill("Retry", onRetry)
                    }
                    return@Column
                }
                VinylCard {
                    SwitchRow("Turn off on a schedule", ui.enabled, onEnabled)
                }
                VinylCard(spacing = 16.dp) {
                    PairRow("Every day", ui.everyday.off, ui.everyday.on) { off, on -> onEveryday(off, on) }
                }
                VinylCard(spacing = 16.dp) {
                    SwitchRow(
                        "Different times on weekends",
                        ui.weekend != null,
                    ) { on -> onWeekend(if (on) time(ui.everyday.off) to time(ui.everyday.on) else null) }
                    ui.weekend?.let { w ->
                        PairRow("Weekends", w.off, w.on) { off, on -> onWeekend(off to on) }
                    }
                }
                Text(
                    "Time zone: ${ui.tzLabel}",
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
                PrimaryPill("Save", onSave, enabled = !ui.busy)
            }
        }
    }
}

private fun time(hhmm: String): LocalTime = LocalTime.parse(hhmm)

/** A switch whose off state is outlined in secondary text: the pale Track colour alone would be under 3:1. */
@Composable
internal fun vinylSwitchColors(): SwitchColors {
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
private fun SwitchRow(label: String, checked: Boolean, onChange: (Boolean) -> Unit) {
    Row(Modifier.fillMaxWidth().heightIn(min = 48.dp), verticalAlignment = Alignment.CenterVertically) {
        Text(label, style = MaterialTheme.typography.titleMedium, modifier = Modifier.weight(1f))
        Switch(checked, onChange, colors = vinylSwitchColors())
    }
}

@Composable
private fun PairRow(title: String, off: String, on: String, onChange: (LocalTime, LocalTime) -> Unit) {
    Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
        Text(title, style = MaterialTheme.typography.titleMedium)
        Row(horizontalArrangement = Arrangement.spacedBy(12.dp), verticalAlignment = Alignment.CenterVertically) {
            Text("Off", style = MaterialTheme.typography.bodyLarge)
            TimeButton(off) { onChange(it, time(on)) }
            Text("On", style = MaterialTheme.typography.bodyLarge)
            TimeButton(on) { onChange(time(off), it) }
        }
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun TimeButton(hhmm: String, onPicked: (LocalTime) -> Unit) {
    var open by remember { mutableStateOf(false) }
    val teal = LocalVinyl.current.teal
    OutlinedButton(
        onClick = { open = true },
        modifier = Modifier.heightIn(min = 48.dp),
        border = BorderStroke(1.5.dp, teal),
        colors = ButtonDefaults.outlinedButtonColors(contentColor = teal),
    ) { Text(hhmm, style = actionText()) }
    if (open) {
        val t = time(hhmm)
        val state = rememberTimePickerState(t.hour, t.minute, is24Hour = true)
        AlertDialog(
            onDismissRequest = { open = false },
            text = { TimePicker(state) },
            confirmButton = {
                TextButton(
                    { open = false; onPicked(LocalTime.of(state.hour, state.minute)) },
                    colors = ButtonDefaults.textButtonColors(contentColor = teal),
                ) { Text("OK", style = actionText()) }
            },
            dismissButton = {
                TextButton({ open = false }, colors = ButtonDefaults.textButtonColors(contentColor = teal)) {
                    Text("Cancel", style = actionText())
                }
            },
        )
    }
}
