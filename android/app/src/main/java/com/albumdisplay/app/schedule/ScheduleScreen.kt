package com.albumdisplay.app.schedule

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Switch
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
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import java.time.LocalTime

@Composable
fun ScheduleScreen(vm: ScheduleViewModel, onDone: () -> Unit) {
    val ui by vm.ui.collectAsStateWithLifecycle()
    LaunchedEffect(ui.saved) { if (ui.saved) onDone() }
    Column(
        Modifier.fillMaxSize().verticalScroll(rememberScrollState()).padding(24.dp),
        verticalArrangement = Arrangement.spacedBy(16.dp),
    ) {
        Text("Schedule", style = MaterialTheme.typography.headlineSmall)
        ui.error?.let { Text(it, color = MaterialTheme.colorScheme.error) }
        if (!ui.loaded) {
            if (ui.busy) CircularProgressIndicator() else Button(onClick = vm::load) { Text("Retry") }
            return@Column
        }
        Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
            Text("Turn off on a schedule", Modifier.weight(1f))
            Switch(ui.enabled, vm::setEnabled)
        }
        PairRow("Every day", ui.everyday.off, ui.everyday.on) { off, on -> vm.setEveryday(off, on) }
        Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
            Text("Different times on weekends", Modifier.weight(1f))
            Switch(
                ui.weekend != null,
                { on -> vm.setWeekend(if (on) time(ui.everyday.off) to time(ui.everyday.on) else null) },
            )
        }
        ui.weekend?.let { w ->
            PairRow("Weekends", w.off, w.on) { off, on -> vm.setWeekend(off to on) }
        }
        Text("Time zone: ${ui.tzLabel}", style = MaterialTheme.typography.bodySmall)
        Button(onClick = vm::save, enabled = !ui.busy, modifier = Modifier.fillMaxWidth()) { Text("Save") }
    }
}

private fun time(hhmm: String): LocalTime = LocalTime.parse(hhmm)

@Composable
private fun PairRow(title: String, off: String, on: String, onChange: (LocalTime, LocalTime) -> Unit) {
    Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
        Text(title, style = MaterialTheme.typography.titleMedium)
        Row(horizontalArrangement = Arrangement.spacedBy(12.dp), verticalAlignment = Alignment.CenterVertically) {
            Text("Off")
            TimeButton(off) { onChange(it, time(on)) }
            Text("On")
            TimeButton(on) { onChange(time(off), it) }
        }
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun TimeButton(hhmm: String, onPicked: (LocalTime) -> Unit) {
    var open by remember { mutableStateOf(false) }
    OutlinedButton(onClick = { open = true }) { Text(hhmm) }
    if (open) {
        val t = time(hhmm)
        val state = rememberTimePickerState(t.hour, t.minute, is24Hour = true)
        AlertDialog(
            onDismissRequest = { open = false },
            text = { TimePicker(state) },
            confirmButton = {
                TextButton({ open = false; onPicked(LocalTime.of(state.hour, state.minute)) }) { Text("OK") }
            },
            dismissButton = { TextButton({ open = false }) { Text("Cancel") } },
        )
    }
}
