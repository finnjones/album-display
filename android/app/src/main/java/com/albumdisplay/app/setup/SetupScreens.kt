package com.albumdisplay.app.setup

import android.content.Intent
import android.os.Build
import android.provider.Settings
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material3.Button
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import com.albumdisplay.app.api.Schedule
import kotlinx.coroutines.launch

private val Body = TextStyle(fontSize = 16.sp)

/** The whole setup flow. [onFinished] is called once on Done; [onCancel] when the user backs out from the first step. */
@Composable
fun SetupScreen(vm: SetupViewModel, onFinished: () -> Unit, onCancel: () -> Unit) {
    val step by vm.step.collectAsStateWithLifecycle()
    LaunchedEffect(step) { if (step == SetupStep.Done) onFinished() }
    Column(
        Modifier.fillMaxSize().verticalScroll(rememberScrollState()).padding(24.dp),
        verticalArrangement = Arrangement.spacedBy(16.dp),
    ) {
        when (val s = step) {
            is SetupStep.EnterLabel -> EnterLabelStep(s, vm, onCancel)
            SetupStep.JoiningHotspot -> Busy("Connecting to the display…", vm::cancel)
            is SetupStep.PickWifi -> PickWifiStep(s, vm)
            SetupStep.SendingWifi -> Busy("Sending your Wi-Fi to the display…", vm::cancel)
            is SetupStep.FindingDisplay -> FindingStep(s, vm)
            is SetupStep.SignIn -> SignInStep(s, vm)
            is SetupStep.ScheduleConfirm -> ScheduleStep(s, vm)
            SetupStep.Done -> Busy("All set.")
        }
    }
}

@Composable
private fun Heading(text: String) = Text(text, style = MaterialTheme.typography.headlineSmall)

@Composable
private fun Para(text: String) = Text(text, style = Body)

@Composable
private fun Err(text: String?) {
    if (text != null) Text(text, style = Body, color = MaterialTheme.colorScheme.error)
}

@Composable
private fun Busy(text: String, onCancel: (() -> Unit)? = null) {
    CircularProgressIndicator()
    Para(text)
    if (onCancel != null) TextButton(onCancel, Modifier.fillMaxWidth()) { Text("Cancel", style = Body) }
}

@Composable
private fun EnterLabelStep(s: SetupStep.EnterLabel, vm: SetupViewModel, onCancel: () -> Unit) {
    var hotspotPw by rememberSaveable { mutableStateOf("") }
    var pop by rememberSaveable { mutableStateOf("") }
    var netName by rememberSaveable { mutableStateOf("") }
    val context = LocalContext.current
    val permissions = { requiredSetupPermissions(Build.VERSION.SDK_INT).toTypedArray() }
    val ask = rememberLauncherForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) { granted ->
        if (granted.values.all { it }) vm.submitLabel(hotspotPw, pop, netName) else vm.onPermissionDenied()
    }
    val scanner = remember { PlayServicesQrScanner(context) }
    val scope = rememberCoroutineScope()
    val startScan = { scope.launch { vm.onScanned(scanner.scan()) }; Unit }
    val askToScan = rememberLauncherForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) { granted ->
        if (granted.values.all { it }) startScan() else vm.onPermissionDenied()
    }
    Heading("Set up your display")
    Para("Scan the code on the display. It's on the display's screen while it waits to be set up.")
    Button({
        val needed = scanSetupPermissions(Build.VERSION.SDK_INT)
        if (needed.isEmpty()) startScan() else askToScan.launch(needed.toTypedArray())
    }, Modifier.fillMaxWidth()) { Text("Scan the code on the display", style = Body) }
    if (!s.showTypedFields) {
        Err(s.error)
        TextButton({ vm.showTypedCodes() }, Modifier.fillMaxWidth()) { Text("Type the codes instead", style = Body) }
        TextButton(onCancel, Modifier.fillMaxWidth()) { Text("Cancel", style = Body) }
        return
    }
    Para("Type the two codes from the display's label.")
    OutlinedTextField(
        hotspotPw, { hotspotPw = it }, Modifier.fillMaxWidth(), singleLine = true,
        label = { Text("Display Wi-Fi password") }, textStyle = Body,
        visualTransformation = PasswordVisualTransformation(),
    )
    OutlinedTextField(
        pop, { pop = it }, Modifier.fillMaxWidth(), singleLine = true,
        label = { Text("Setup code") }, textStyle = Body,
        keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Ascii),
    )
    if (s.showNameField) {
        OutlinedTextField(
            netName, { netName = it }, Modifier.fillMaxWidth(), singleLine = true,
            label = { Text("Display network name") }, textStyle = Body,
            supportingText = { Text("Optional. Looks like AlbumDisplay-1234.") },
        )
    }
    Err(s.error)
    if (s.locationOff) {
        OutlinedButton(
            { context.startActivity(Intent(Settings.ACTION_LOCATION_SOURCE_SETTINGS).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)) },
            Modifier.fillMaxWidth(),
        ) { Text("Open location settings", style = Body) }
    }
    Button({ ask.launch(permissions()) }, Modifier.fillMaxWidth(), enabled = hotspotPw.isNotBlank() && pop.isNotBlank()) {
        Text("Connect to display", style = Body)
    }
    TextButton(onCancel, Modifier.fillMaxWidth()) { Text("Cancel", style = Body) }
}

@Composable
private fun PickWifiStep(s: SetupStep.PickWifi, vm: SetupViewModel) {
    var ssid by rememberSaveable { mutableStateOf("") }
    var pw by rememberSaveable { mutableStateOf("") }
    Heading("Choose your Wi-Fi")
    Para("Pick the network the display should use at home. Use a 2.4 GHz network.")
    s.networks.forEach { n ->
        OutlinedButton({ ssid = n }, Modifier.fillMaxWidth()) { Text(n, style = Body) }
    }
    OutlinedTextField(ssid, { ssid = it }, Modifier.fillMaxWidth(), singleLine = true, label = { Text("Network name") }, textStyle = Body)
    OutlinedTextField(
        pw, { pw = it }, Modifier.fillMaxWidth(), singleLine = true, label = { Text("Wi-Fi password") }, textStyle = Body,
        visualTransformation = PasswordVisualTransformation(),
    )
    Err(s.error)
    Button({ vm.chooseWifi(ssid, pw) }, Modifier.fillMaxWidth(), enabled = ssid.isNotBlank()) { Text("Send to display", style = Body) }
}

@Composable
private fun FindingStep(s: SetupStep.FindingDisplay, vm: SetupViewModel) {
    if (s.error == null) {
        Busy("Looking for the display on your Wi-Fi…", vm::cancel)
    } else {
        Heading("Display not found")
        Err(s.error)
        Button({ vm.retryFind() }, Modifier.fillMaxWidth()) { Text("Try again", style = Body) }
    }
}

@Composable
private fun SignInStep(s: SetupStep.SignIn, vm: SetupViewModel) {
    val launch = rememberLauncherForActivityResult(ActivityResultContracts.StartActivityForResult()) { vm.onSignInResult(it.data) }
    Heading("Link Spotify")
    if (s.busy) {
        Busy("Linking the display to Spotify…", vm::cancel)
        return
    }
    Para("Sign in to Spotify so the display can show what is playing.")
    Err(s.error)
    Button({ launch.launch(vm.signInIntent()) }, Modifier.fillMaxWidth()) { Text("Sign in with Spotify", style = Body) }
}

private fun Schedule.describe(): String =
    if (!enabled) "The display stays on all the time."
    else "Off at ${everyday.off}, back on at ${everyday.on}, every day."

@Composable
private fun ScheduleStep(s: SetupStep.ScheduleConfirm, vm: SetupViewModel) {
    Heading("Sleep schedule")
    Para(s.schedule.describe())
    Para("You can change this later in the app.")
    Err(s.error)
    Spacer(Modifier.height(8.dp))
    Row(Modifier.fillMaxWidth()) {
        Button({ vm.confirmSchedule() }, Modifier.fillMaxWidth(), enabled = !s.busy) { Text(if (s.busy) "Saving…" else "Looks good", style = Body) }
    }
}
