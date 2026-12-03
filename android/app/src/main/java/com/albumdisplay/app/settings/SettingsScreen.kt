package com.albumdisplay.app.settings

import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import com.albumdisplay.app.setup.SetupMode

/** [startRelink] opens the Spotify sign-in once on arrival (Home's "Link Spotify" button). */
@Composable
fun SettingsScreen(
    vm: SettingsViewModel,
    startRelink: Boolean,
    onBack: () -> Unit,
    onOpenSetup: (SetupMode) -> Unit,
    onDisplayGone: () -> Unit,
) {
    val ui by vm.ui.collectAsStateWithLifecycle()
    val info by vm.info.collectAsStateWithLifecycle()
    var confirmReset by remember { mutableStateOf(false) }
    var autoStarted by rememberSaveable { mutableStateOf(false) }
    val signIn = rememberLauncherForActivityResult(ActivityResultContracts.StartActivityForResult()) { vm.onSignInResult(it.data) }

    LaunchedEffect(vm) { vm.refresh() }
    LaunchedEffect(vm) {
        vm.events.collect {
            when (it) {
                is SettingsEvent.OpenSetup -> onOpenSetup(it.mode)
                SettingsEvent.DisplayGone -> onDisplayGone()
            }
        }
    }
    LaunchedEffect(startRelink) {
        if (startRelink && !autoStarted) {
            autoStarted = true
            signIn.launch(vm.signInIntent())
        }
    }

    Column(
        Modifier.fillMaxSize().verticalScroll(rememberScrollState()).padding(24.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        Text("Settings", style = MaterialTheme.typography.headlineSmall)
        info?.let {
            Text(it.name, style = MaterialTheme.typography.titleMedium)
            Text("Firmware ${it.firmware}", style = MaterialTheme.typography.bodySmall)
        }
        if (ui.spotify.isNotEmpty()) Text("Spotify: ${spotifyLabel(ui.spotify)}")
        ui.error?.let { Text(it, color = MaterialTheme.colorScheme.error) }
        ui.notice?.let { Text(it) }

        Button({ signIn.launch(vm.signInIntent()) }, Modifier.fillMaxWidth(), enabled = !ui.busy) { Text("Re-link Spotify") }
        OutlinedButton(vm::unlinkSpotify, Modifier.fillMaxWidth(), enabled = !ui.busy) { Text("Unlink Spotify") }
        OutlinedButton(vm::changeWifi, Modifier.fillMaxWidth(), enabled = !ui.busy) { Text("Change Wi-Fi") }
        OutlinedButton({ confirmReset = true }, Modifier.fillMaxWidth(), enabled = !ui.busy) { Text("Reset display") }
        OutlinedButton(vm::forgetDisplay, Modifier.fillMaxWidth(), enabled = !ui.busy) { Text("Forget this display") }
        TextButton(onBack, Modifier.fillMaxWidth()) { Text("Back") }
    }

    if (confirmReset) {
        AlertDialog(
            onDismissRequest = { confirmReset = false },
            title = { Text("Reset the display?") },
            text = { Text("This erases the display's Wi-Fi and Spotify details. You will need to set it up again.") },
            confirmButton = { TextButton({ confirmReset = false; vm.resetDisplay() }) { Text("Reset") } },
            dismissButton = { TextButton({ confirmReset = false }) { Text("Cancel") } },
        )
    }
}

private fun spotifyLabel(s: String) = when (s) {
    "linked" -> "linked"
    "needs_relink" -> "needs to be linked again"
    "not_linked" -> "not linked"
    else -> s
}
