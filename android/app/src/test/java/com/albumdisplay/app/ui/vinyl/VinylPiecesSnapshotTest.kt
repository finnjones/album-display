package com.albumdisplay.app.ui.vinyl

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.material3.MaterialTheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import app.cash.paparazzi.DeviceConfig
import app.cash.paparazzi.Paparazzi
import com.albumdisplay.app.ui.theme.VinylTheme
import org.junit.Rule
import org.junit.Test

class VinylPiecesSnapshotTest {
    @get:Rule
    val paparazzi = Paparazzi(
        deviceConfig = DeviceConfig.PIXEL_5.copy(screenHeight = 690),
        renderingMode = com.android.ide.common.rendering.api.SessionParams.RenderingMode.SHRINK,
    )

    @Composable
    private fun Pieces() {
        Column(
            Modifier.fillMaxWidth().background(MaterialTheme.colorScheme.background).padding(bottom = 16.dp),
            verticalArrangement = Arrangement.spacedBy(16.dp),
        ) {
            StripeBand()
            Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(16.dp)) {
                VinylRecord(spinning = false, modifier = Modifier.size(160.dp))
                SpinningRecord()
            }
        }
    }

    @Test fun piecesLight() = paparazzi.snapshot { VinylTheme(dark = false) { Pieces() } }

    @Test fun piecesDark() = paparazzi.snapshot { VinylTheme(dark = true) { Pieces() } }
}
