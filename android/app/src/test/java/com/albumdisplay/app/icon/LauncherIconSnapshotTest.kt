package com.albumdisplay.app.icon

import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ColorFilter
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.unit.dp
import androidx.compose.foundation.layout.fillMaxWidth
import app.cash.paparazzi.DeviceConfig
import app.cash.paparazzi.Paparazzi
import com.albumdisplay.app.R
import org.junit.Rule
import org.junit.Test

/** Renders the adaptive icon as a launcher would: circle and squircle masks, and the themed monochrome layer. */
class LauncherIconSnapshotTest {
    @get:Rule
    val paparazzi = Paparazzi(deviceConfig = DeviceConfig.PIXEL_5)

    @Composable
    private fun Layered(shape: androidx.compose.ui.graphics.Shape) {
        Box(Modifier.size(104.dp).clip(shape)) {
            Image(painterResource(R.drawable.ic_launcher_background), null, Modifier.size(104.dp))
            Image(painterResource(R.drawable.ic_launcher_foreground), null, Modifier.size(104.dp))
        }
    }

    @Composable
    private fun Themed(bg: Color, fg: Color) {
        Box(Modifier.size(104.dp).clip(CircleShape).background(bg)) {
            Image(
                painterResource(R.drawable.ic_launcher_monochrome), null, Modifier.size(104.dp),
                colorFilter = ColorFilter.tint(fg),
            )
        }
    }

    @Test fun icon() = paparazzi.snapshot {
        Box(Modifier.fillMaxWidth().background(Color(0xFF8A8F98)).padding(16.dp)) {
            Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                Layered(CircleShape)
                Layered(RoundedCornerShape(28.dp))
                Themed(Color(0xFFE8DEF8), Color(0xFF1D192B))
            }
        }
    }

    @Test fun iconSmall() = paparazzi.snapshot {
        Box(Modifier.fillMaxWidth().background(Color(0xFF8A8F98)).padding(16.dp)) {
            Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                Box(Modifier.size(48.dp).clip(CircleShape)) {
                    Image(painterResource(R.drawable.ic_launcher_background), null, Modifier.size(48.dp))
                    Image(painterResource(R.drawable.ic_launcher_foreground), null, Modifier.size(48.dp))
                }
                Box(Modifier.size(48.dp).clip(RoundedCornerShape(14.dp))) {
                    Image(painterResource(R.drawable.ic_launcher_background), null, Modifier.size(48.dp))
                    Image(painterResource(R.drawable.ic_launcher_foreground), null, Modifier.size(48.dp))
                }
            }
        }
    }
}
