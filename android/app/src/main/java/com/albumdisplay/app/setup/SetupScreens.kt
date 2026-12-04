package com.albumdisplay.app.setup

import android.content.Intent
import android.os.Build
import android.provider.Settings
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.systemBars
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.selection.selectableGroup
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.OutlinedTextFieldDefaults
import androidx.compose.material3.RadioButton
import androidx.compose.material3.RadioButtonDefaults
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.TextFieldColors
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import com.albumdisplay.app.api.Schedule
import com.albumdisplay.app.ui.theme.LocalVinyl
import com.albumdisplay.app.ui.vinyl.SpinningRecord
import com.albumdisplay.app.ui.vinyl.StripeBand
import com.albumdisplay.app.ui.vinyl.recordRim
import kotlinx.coroutines.launch

/** The whole setup flow. [onFinished] is called once on Done; [onCancel] when the user backs out from the first step. */
@Composable
fun SetupScreen(vm: SetupViewModel, onFinished: () -> Unit, onCancel: () -> Unit) {
    val step by vm.step.collectAsStateWithLifecycle()
    LaunchedEffect(step) { if (step == SetupStep.Done) onFinished() }
    when (val s = step) {
        is SetupStep.EnterLabel -> EnterLabelStep(s, vm, onCancel)
        SetupStep.JoiningHotspot -> BusyContent("Connecting to the display…", vm::cancel)
        is SetupStep.PickWifi -> PickWifiContent(s, onSend = vm::chooseWifi)
        SetupStep.SendingWifi -> BusyContent("Sending your Wi-Fi to the display…", vm::cancel)
        is SetupStep.FindingDisplay -> FindingDisplayContent(s, onRetry = vm::retryFind, onCancel = vm::cancel)
        is SetupStep.SignIn -> SignInStep(s, vm)
        is SetupStep.ScheduleConfirm -> ScheduleConfirmContent(s, onConfirm = vm::confirmSchedule)
        SetupStep.Done -> BusyContent("All set.")
    }
}

// ---- Wiring: permission launchers, the scanner and the Spotify sign-in stay here, outside the stateless contents.

@Composable
private fun EnterLabelStep(s: SetupStep.EnterLabel, vm: SetupViewModel, onCancel: () -> Unit) {
    // The typed values waiting for the permission answer (the fields themselves live in EnterLabelContent).
    var pendingPw by rememberSaveable { mutableStateOf("") }
    var pendingPop by rememberSaveable { mutableStateOf("") }
    var pendingName by rememberSaveable { mutableStateOf("") }
    val context = LocalContext.current
    val permissions = { requiredSetupPermissions(Build.VERSION.SDK_INT).toTypedArray() }
    val ask = rememberLauncherForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) { granted ->
        if (granted.values.all { it }) vm.submitLabel(pendingPw, pendingPop, pendingName) else vm.onPermissionDenied()
    }
    val scanner = remember { PlayServicesQrScanner(context) }
    val scope = rememberCoroutineScope()
    val startScan = { scope.launch { vm.onScanned(scanner.scan()) }; Unit }
    val askToScan = rememberLauncherForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) { granted ->
        if (granted.values.all { it }) startScan() else vm.onPermissionDenied()
    }
    EnterLabelContent(
        s,
        onScan = {
            val needed = scanSetupPermissions(Build.VERSION.SDK_INT)
            if (needed.isEmpty()) startScan() else askToScan.launch(needed.toTypedArray())
        },
        onTypeInstead = vm::showTypedCodes,
        onConnect = { pw, pop, name ->
            pendingPw = pw
            pendingPop = pop
            pendingName = name
            ask.launch(permissions())
        },
        onOpenLocation = {
            context.startActivity(Intent(Settings.ACTION_LOCATION_SOURCE_SETTINGS).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
        },
        onCancel = onCancel,
    )
}

@Composable
private fun SignInStep(s: SetupStep.SignIn, vm: SetupViewModel) {
    val launch = rememberLauncherForActivityResult(ActivityResultContracts.StartActivityForResult()) { vm.onSignInResult(it.data) }
    SignInContent(s, onSignIn = { launch.launch(vm.signInIntent()) }, onCancel = vm::cancel)
}

// ---- Stateless step contents (snapshot-tested).

/**
 * First step. Scanning is the main action; typing the codes is the backup. [onConnect] gets
 * (display Wi-Fi password, setup code, display network name).
 */
@Composable
fun EnterLabelContent(
    s: SetupStep.EnterLabel,
    onScan: () -> Unit,
    onTypeInstead: () -> Unit,
    onConnect: (String, String, String) -> Unit,
    onOpenLocation: () -> Unit,
    onCancel: () -> Unit,
) {
    var hotspotPw by rememberSaveable { mutableStateOf("") }
    var pop by rememberSaveable { mutableStateOf("") }
    var netName by rememberSaveable { mutableStateOf("") }
    SetupPage {
        ScanArt()
        Heading("Set up your display")
        Para("Scan the code on the display. It's on the display's screen while it waits to be set up.")
        if (!s.showTypedFields) {
            PrimaryPill("Scan the code on the display", onScan)
            Err(s.error)
            QuietAction("Type the codes instead", onTypeInstead, LocalVinyl.current.teal)
            QuietAction("Cancel", onCancel, MaterialTheme.colorScheme.onSurfaceVariant)
            return@SetupPage
        }
        // Typing: the scan stays one tap away, but the form's own button leads.
        OutlinePill("Scan the code on the display", onScan)
        Para("Type the two codes from the display's label.")
        OutlinedTextField(
            hotspotPw, { hotspotPw = it }, Modifier.fillMaxWidth(), singleLine = true,
            label = { Text("Display Wi-Fi password") }, textStyle = fieldText(),
            visualTransformation = PasswordVisualTransformation(), colors = vinylFieldColors(), shape = FieldShape,
        )
        OutlinedTextField(
            pop, { pop = it }, Modifier.fillMaxWidth(), singleLine = true,
            label = { Text("Setup code") }, textStyle = fieldText(),
            keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Ascii), colors = vinylFieldColors(), shape = FieldShape,
        )
        if (s.showNameField) {
            OutlinedTextField(
                netName, { netName = it }, Modifier.fillMaxWidth(), singleLine = true,
                label = { Text("Display network name") }, textStyle = fieldText(),
                supportingText = { Text("Optional. Looks like AlbumDisplay-1234.") }, colors = vinylFieldColors(), shape = FieldShape,
            )
        }
        Err(s.error)
        if (s.locationOff) OutlinePill("Open location settings", onOpenLocation)
        PrimaryPill(
            "Connect to display",
            { onConnect(hotspotPw, pop, netName) },
            enabled = hotspotPw.isNotBlank() && pop.isNotBlank(),
        )
        QuietAction("Cancel", onCancel, MaterialTheme.colorScheme.onSurfaceVariant)
    }
}

/** [onSend] gets (network name, Wi-Fi password). */
@Composable
fun PickWifiContent(s: SetupStep.PickWifi, onSend: (String, String) -> Unit) {
    var ssid by rememberSaveable { mutableStateOf("") }
    var pw by rememberSaveable { mutableStateOf("") }
    SetupPage {
        Heading("Choose your Wi-Fi")
        Para("Pick the network the display should use at home. Use a 2.4 GHz network.")
        if (s.networks.isNotEmpty()) {
            Surface(color = MaterialTheme.colorScheme.surfaceContainer, shape = CardShape) {
                Column(Modifier.fillMaxWidth().padding(vertical = 6.dp).selectableGroup()) {
                    s.networks.forEachIndexed { i, n ->
                        if (i > 0) HorizontalDivider(Modifier.padding(horizontal = 20.dp), color = LocalVinyl.current.track)
                        NetworkRow(n, selected = ssid == n) { ssid = n }
                    }
                }
            }
        }
        OutlinedTextField(
            ssid, { ssid = it }, Modifier.fillMaxWidth(), singleLine = true,
            label = { Text("Network name") }, textStyle = fieldText(), colors = vinylFieldColors(), shape = FieldShape,
        )
        OutlinedTextField(
            pw, { pw = it }, Modifier.fillMaxWidth(), singleLine = true,
            label = { Text("Wi-Fi password") }, textStyle = fieldText(),
            visualTransformation = PasswordVisualTransformation(), colors = vinylFieldColors(), shape = FieldShape,
        )
        Err(s.error)
        PrimaryPill("Send to display", { onSend(ssid, pw) }, enabled = ssid.isNotBlank())
    }
}

@Composable
private fun NetworkRow(name: String, selected: Boolean, onClick: () -> Unit) {
    Row(
        Modifier
            .fillMaxWidth()
            .heightIn(min = 52.dp)
            .selectable(selected = selected, role = Role.RadioButton, onClick = onClick)
            .padding(start = 8.dp, end = 20.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        RadioButton(
            selected = selected,
            onClick = null,
            modifier = Modifier.padding(horizontal = 12.dp),
            colors = RadioButtonDefaults.colors(
                selectedColor = MaterialTheme.colorScheme.primary,
                unselectedColor = MaterialTheme.colorScheme.onSurfaceVariant,
            ),
        )
        Text(name, style = MaterialTheme.typography.bodyLarge)
    }
}

@Composable
fun FindingDisplayContent(s: SetupStep.FindingDisplay, onRetry: () -> Unit, onCancel: () -> Unit) {
    if (s.error == null) {
        BusyContent("Looking for the display on your Wi-Fi…", onCancel)
        return
    }
    SetupPage {
        Heading("Display not found")
        Err(s.error)
        PrimaryPill("Try again", onRetry)
    }
}

@Composable
fun SignInContent(s: SetupStep.SignIn, onSignIn: () -> Unit, onCancel: () -> Unit) {
    SetupPage {
        Heading("Link Spotify")
        if (s.busy) {
            BusyBody("Linking the display to Spotify…", onCancel)
            return@SetupPage
        }
        Para("Sign in to Spotify so the display can show what is playing.")
        Err(s.error)
        PrimaryPill("Sign in with Spotify", onSignIn)
    }
}

private fun Schedule.describe(): String =
    if (!enabled) "The display stays on all the time."
    else "Off at ${everyday.off}, back on at ${everyday.on}, every day."

@Composable
fun ScheduleConfirmContent(s: SetupStep.ScheduleConfirm, onConfirm: () -> Unit) {
    SetupPage {
        Heading("Sleep schedule")
        Surface(color = MaterialTheme.colorScheme.surfaceContainer, shape = CardShape) {
            Text(
                s.schedule.describe(),
                style = MaterialTheme.typography.titleMedium,
                modifier = Modifier.fillMaxWidth().padding(20.dp),
            )
        }
        Para("You can change this later in the app.")
        Err(s.error)
        PrimaryPill(if (s.busy) "Saving…" else "Looks good", onConfirm, enabled = !s.busy)
    }
}

/** A step that is waiting: a spinning record, what is happening, and Cancel when it can be cancelled. */
@Composable
fun BusyContent(text: String, onCancel: (() -> Unit)? = null) {
    SetupPage { BusyBody(text, onCancel) }
}

@Composable
private fun BusyBody(text: String, onCancel: (() -> Unit)?) {
    Column(
        Modifier.fillMaxWidth().padding(top = 56.dp),
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.spacedBy(28.dp),
    ) {
        SpinningRecord(Modifier.size(120.dp).recordRim(LocalVinyl.current.track))
        Text(text, style = MaterialTheme.typography.titleLarge, textAlign = TextAlign.Center)
        if (onCancel != null) QuietAction("Cancel", onCancel, MaterialTheme.colorScheme.onSurfaceVariant)
    }
}

// ---- Shared pieces.

private val CardShape = RoundedCornerShape(20.dp)
private val FieldShape = RoundedCornerShape(16.dp)

/** Every step: the stripe band at the top, then the step on the cream background, scrolling if it must. */
@Composable
private fun SetupPage(content: @Composable ColumnScope.() -> Unit) {
    Surface(Modifier.fillMaxSize(), color = MaterialTheme.colorScheme.background) {
        Column(
            Modifier
                .fillMaxSize()
                .windowInsetsPadding(WindowInsets.systemBars)
                .verticalScroll(rememberScrollState()),
        ) {
            StripeBand()
            Column(
                Modifier.fillMaxWidth().padding(start = 24.dp, end = 24.dp, top = 28.dp, bottom = 32.dp),
                verticalArrangement = Arrangement.spacedBy(16.dp),
                content = content,
            )
        }
    }
}

@Composable
private fun Heading(text: String) = Text(text, style = MaterialTheme.typography.headlineMedium)

@Composable
private fun Para(text: String) =
    Text(text, style = MaterialTheme.typography.bodyLarge, color = MaterialTheme.colorScheme.onSurfaceVariant)

@Composable
private fun Err(text: String?) {
    if (text != null) Text(text, style = MaterialTheme.typography.bodyLarge, color = MaterialTheme.colorScheme.error)
}

@Composable
private fun actionText(): TextStyle =
    MaterialTheme.typography.labelLarge.copy(fontSize = 16.sp, fontWeight = FontWeight.Bold)

@Composable
private fun fieldText(): TextStyle = MaterialTheme.typography.bodyLarge

@Composable
private fun PrimaryPill(text: String, onClick: () -> Unit, enabled: Boolean = true) {
    Button(onClick, Modifier.fillMaxWidth().heightIn(min = 56.dp), enabled = enabled) {
        Text(text, style = actionText())
    }
}

/** A secondary full-width pill: outlined in teal (meets 3:1 as a boundary and 4.5:1 as text). */
@Composable
private fun OutlinePill(text: String, onClick: () -> Unit) {
    val teal = LocalVinyl.current.teal
    OutlinedButton(
        onClick,
        Modifier.fillMaxWidth().heightIn(min = 56.dp),
        border = BorderStroke(1.5.dp, teal),
        colors = ButtonDefaults.outlinedButtonColors(contentColor = teal),
    ) { Text(text, style = actionText()) }
}

/** A text-only action. [color] is teal or secondary text: never primary, which is under 4.5:1 on the background. */
@Composable
private fun QuietAction(text: String, onClick: () -> Unit, color: Color) {
    TextButton(
        onClick,
        Modifier.fillMaxWidth().heightIn(min = 48.dp),
        colors = ButtonDefaults.textButtonColors(contentColor = color),
    ) { Text(text, style = actionText()) }
}

/** Field outlines in secondary text (Track would be under 3:1); focused in the text colour. */
@Composable
private fun vinylFieldColors(): TextFieldColors {
    val c = MaterialTheme.colorScheme
    return OutlinedTextFieldDefaults.colors(
        focusedBorderColor = c.onSurface,
        unfocusedBorderColor = c.onSurfaceVariant,
        focusedLabelColor = c.onSurface,
        unfocusedLabelColor = c.onSurfaceVariant,
        cursorColor = c.primary,
        focusedSupportingTextColor = c.onSurfaceVariant,
        unfocusedSupportingTextColor = c.onSurfaceVariant,
    )
}

/** Decoration for the first step: the display's panel showing a code, drawn small. Not a real code. */
@Composable
private fun ScanArt() {
    val v = LocalVinyl.current
    val bezel = Color(0xFF14100D)
    val lit = Color(0xFFF3E6CC)
    Box(Modifier.padding(bottom = 4.dp)) {
        Canvas(Modifier.size(96.dp)) {
            val corner = CornerRadius(size.minDimension * 0.12f)
            drawRoundRect(bezel, cornerRadius = corner)
            drawRoundRect(v.track, cornerRadius = corner, style = Stroke(width = 1.dp.toPx()))
            val n = 21
            val quiet = size.minDimension * 0.78f
            val origin = (size.minDimension - quiet) / 2f
            drawRect(lit, topLeft = Offset(origin, origin), size = Size(quiet, quiet))
            val cell = quiet / (n + 4)
            val start = origin + cell * 2
            for (y in 0 until n) for (x in 0 until n) {
                if (fakeModule(x, y, n)) {
                    drawRect(bezel, topLeft = Offset(start + x * cell, start + y * cell), size = Size(cell, cell))
                }
            }
        }
    }
}

private fun fakeModule(x: Int, y: Int, n: Int): Boolean {
    fun finder(fx: Int, fy: Int): Boolean? {
        val dx = x - fx
        val dy = y - fy
        if (dx !in -1..7 || dy !in -1..7) return null
        if (dx == -1 || dy == -1 || dx == 7 || dy == 7) return false
        val ring = minOf(dx, dy, 6 - dx, 6 - dy)
        return ring != 1
    }
    finder(0, 0)?.let { return it }
    finder(n - 7, 0)?.let { return it }
    finder(0, n - 7)?.let { return it }
    if (x == 6) return y % 2 == 0
    if (y == 6) return x % 2 == 0
    val h = (x * 73856093) xor (y * 19349663) xor 0x5bd1e995
    return (h ushr 7) % 5 < 2
}
