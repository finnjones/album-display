package com.albumdisplay.app.home

import android.graphics.Bitmap
import androidx.compose.foundation.Image
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Slider
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.FilterQuality
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.LifecycleStartEffect
import androidx.lifecycle.compose.collectAsStateWithLifecycle

/** Polls only while the screen is started (visible). [onRelink] opens the Spotify sign-in. */
@Composable
fun HomeScreen(vm: HomeViewModel, onRelink: () -> Unit) {
    LifecycleStartEffect(vm) {
        vm.start()
        onStopOrDispose { vm.stop() }
    }
    val ui by vm.ui.collectAsStateWithLifecycle()
    HomeContent(
        ui,
        onRetry = vm::refresh,
        onSetOn = vm::setOn,
        onUseSchedule = vm::useSchedule,
        onBrightnessDrag = vm::onBrightnessDrag,
        onBrightnessRelease = vm::onBrightnessRelease,
        onRelink = onRelink,
    )
}

@Composable
fun HomeContent(
    ui: HomeUi,
    onRetry: () -> Unit,
    onSetOn: (Boolean) -> Unit,
    onUseSchedule: () -> Unit,
    onBrightnessDrag: (Int) -> Unit,
    onBrightnessRelease: () -> Unit,
    onRelink: () -> Unit,
) {
    Column(
        Modifier.fillMaxSize().verticalScroll(rememberScrollState()).padding(24.dp),
        verticalArrangement = Arrangement.spacedBy(16.dp),
    ) {
        if (ui.unreachable) {
            Text("Can't reach the display", style = MaterialTheme.typography.titleMedium, color = MaterialTheme.colorScheme.error)
            Button(onClick = onRetry) { Text("Retry") }
        }
        if (ui.loading) {
            CircularProgressIndicator()
            return@Column
        }
        Cover(ui.coverPixels)
        ui.coverTitle?.let { Text(it, style = MaterialTheme.typography.titleMedium) }
        Text(ui.status, style = MaterialTheme.typography.bodyLarge)
        Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
            Button(onClick = { onSetOn(!ui.on) }) { Text(if (ui.on) "Turn off" else "Turn on") }
            if (ui.overrideActive) OutlinedButton(onClick = onUseSchedule) { Text("Use schedule") }
        }
        Text("Brightness", style = MaterialTheme.typography.labelLarge)
        Slider(
            value = ui.brightness.toFloat(),
            onValueChange = { onBrightnessDrag(it.toInt()) },
            onValueChangeFinished = onBrightnessRelease,
            valueRange = 0f..100f,
        )
        if (ui.needsRelink) {
            Text("Spotify needs to be linked again.", color = MaterialTheme.colorScheme.error)
            Button(onClick = onRelink) { Text("Link Spotify") }
        }
        if (ui.lastError.isNotEmpty()) {
            Text("Display error: ${ui.lastError}", style = MaterialTheme.typography.bodySmall)
        }
    }
}

@Composable
private fun Cover(pixels: IntArray?) {
    val image = remember(pixels?.contentHashCode()) {
        pixels?.let { Bitmap.createBitmap(it, 64, 64, Bitmap.Config.ARGB_8888).asImageBitmap() }
    }
    if (image != null) {
        // No smoothing: show the 64x64 panel pixels as they are.
        Image(image, "Album cover", Modifier.fillMaxWidth().aspectRatio(1f), filterQuality = FilterQuality.None)
    }
}
