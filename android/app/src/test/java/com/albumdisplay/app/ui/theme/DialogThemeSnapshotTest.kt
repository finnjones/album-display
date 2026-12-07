package com.albumdisplay.app.ui.theme

import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TimePicker
import androidx.compose.material3.rememberTimePickerState
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import app.cash.paparazzi.DeviceConfig
import app.cash.paparazzi.Paparazzi
import org.junit.Rule
import org.junit.Test

/** Paparazzi cannot render Dialog windows, so the picker and a dialog-coloured Surface are drawn inline. */
@OptIn(ExperimentalMaterial3Api::class)
class DialogThemeSnapshotTest {
    @get:Rule
    val paparazzi = Paparazzi(deviceConfig = DeviceConfig.PIXEL_5)

    @Composable
    private fun Content() {
        Column(Modifier.padding(16.dp)) {
            // AlertDialog's container is surfaceContainerHigh.
            Surface(color = MaterialTheme.colorScheme.surfaceContainerHigh, shape = MaterialTheme.shapes.extraLarge) {
                Column(Modifier.padding(24.dp)) {
                    Text("Reset the display?", style = MaterialTheme.typography.headlineSmall)
                    Text("Dialog container colour.", color = MaterialTheme.colorScheme.onSurfaceVariant)
                    TimePicker(rememberTimePickerState(7, 30, is24Hour = false))
                }
            }
        }
    }

    @Test fun timePickerAndDialogLight() = paparazzi.snapshot { VinylTheme(dark = false) { Surface { Content() } } }
    @Test fun timePickerAndDialogDark() = paparazzi.snapshot { VinylTheme(dark = true) { Surface { Content() } } }
}
