package com.albumdisplay.app.settings

import android.app.Activity
import android.content.ActivityNotFoundException
import android.content.Context
import android.content.ContextWrapper
import android.content.Intent
import android.net.Uri
import android.os.PowerManager
import android.provider.Settings
import android.view.WindowManager
import androidx.core.app.NotificationManagerCompat
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.compose.LifecycleEventEffect
import androidx.activity.compose.BackHandler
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
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Surface
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.produceState
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import com.albumdisplay.app.api.Info
import com.albumdisplay.app.domain.HealthLine
import com.albumdisplay.app.spotify.OwnAppGuide
import com.albumdisplay.app.spotify.SpotifyApps
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import com.albumdisplay.app.setup.SetupMode
import com.albumdisplay.app.ui.theme.LocalVinyl
import com.albumdisplay.app.ui.vinyl.DestructivePill
import com.albumdisplay.app.ui.vinyl.OutlinePill
import com.albumdisplay.app.ui.vinyl.PrimaryPill
import com.albumdisplay.app.ui.vinyl.StripeBand
import com.albumdisplay.app.ui.vinyl.SwitchRow
import com.albumdisplay.app.ui.vinyl.VinylCard
import com.albumdisplay.app.ui.vinyl.actionText

/** [startRelink] opens the Spotify sign-in once on arrival (Home's "Link Spotify" button). */
@Composable
fun SettingsScreen(
    vm: SettingsViewModel,
    updates: UpdatesViewModel,
    startRelink: Boolean,
    onBack: () -> Unit,
    onOpenSetup: (SetupMode) -> Unit,
    onDisplayGone: () -> Unit,
    clockVm: ClockViewModel,
) {
    val ui by vm.ui.collectAsStateWithLifecycle()
    val info by vm.info.collectAsStateWithLifecycle()
    val developer by vm.developer.collectAsStateWithLifecycle()
    val health by vm.health.collectAsStateWithLifecycle()
    val phoneLink by vm.phoneLink.collectAsStateWithLifecycle()
    val clock by clockVm.ui.collectAsStateWithLifecycle()
    val ownClientId by vm.ownClientId.collectAsStateWithLifecycle()
    val ownAppOpen by vm.ownAppOpen.collectAsStateWithLifecycle()
    val updatesUi by updates.ui.collectAsStateWithLifecycle()
    val nowMs by produceState(System.currentTimeMillis()) {
        while (true) {
            delay(30_000)
            value = System.currentTimeMillis()
        }
    }
    var confirmReset by remember { mutableStateOf(false) }
    var autoStarted by rememberSaveable { mutableStateOf(false) }
    val signIn = rememberLauncherForActivityResult(ActivityResultContracts.StartActivityForResult()) { vm.onSignInResult(it.data) }
    val scope = rememberCoroutineScope()
    val startSignIn = { clientId: String? -> scope.launch { signIn.launch(vm.signInIntent(clientId)) }; Unit }

    LaunchedEffect(vm) { vm.refresh() }
    LaunchedEffect(clockVm) { clockVm.refresh() }
    LaunchedEffect(updates) { updates.refresh() }
    KeepScreenOn(updatesUi.busy)
    val context = LocalContext.current
    // Both are changed in system settings, so read them again each time the user comes back here.
    LifecycleEventEffect(Lifecycle.Event.ON_RESUME) {
        val power = context.getSystemService(Context.POWER_SERVICE) as PowerManager
        vm.setSystemChecks(
            accessGranted = NotificationManagerCompat.getEnabledListenerPackages(context).contains(context.packageName),
            batteryOptimised = !power.isIgnoringBatteryOptimizations(context.packageName),
        )
    }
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

    BackHandler(enabled = ownAppOpen) { vm.closeOwnApp() }
    if (ownAppOpen) {
        // Starts from the remembered ID each time the guide opens; what is typed after that is kept.
        var typedId by rememberSaveable(ownClientId) { mutableStateOf(ownClientId) }
        OwnAppPage(
            ui, typedId, { typedId = it }, inUse = ownClientId.isNotEmpty(),
            onSignIn = { startSignIn(it) },
            onBuiltIn = { startSignIn(SpotifyApps.builtIn) },
            onCancel = vm::closeOwnApp,
        )
        return
    }

    SettingsContent(
        ui,
        info,
        developer,
        health,
        updatesUi,
        nowMs,
        confirmReset,
        busyDisabled = ui.busy,
        onUpdateApp = updates::updateApp,
        onUpdateDisplay = updates::updateDisplay,
        onCheck = { updates.refresh(force = true) },
        onRelinkSpotify = { startSignIn(null) },
        onUnlink = vm::unlinkSpotify,
        onChangeWifi = vm::changeWifi,
        onAskReset = { confirmReset = true },
        onForget = vm::forgetDisplay,
        onCancelReset = { confirmReset = false },
        onConfirmReset = { confirmReset = false; vm.resetDisplay() },
        onDeveloper = { vm.setDeveloper(it) },
        phoneLink = phoneLink,
        onPhoneLink = { vm.setPhoneLink(it) },
        onAllowAccess = { context.openSettings(Intent(Settings.ACTION_NOTIFICATION_LISTENER_SETTINGS)) },
        onBattery = {
            context.openSettings(
                Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, Uri.fromParts("package", context.packageName, null)),
            )
        },
        clock = clock,
        onClockEnabled = clockVm::setEnabled,
        onClockFace = clockVm::setFace,
        onClockBrightnessDrag = clockVm::onBrightnessDrag,
        onClockBrightnessRelease = clockVm::onBrightnessRelease,
        onClockHour24 = clockVm::setHour24,
        onClockIdle = clockVm::setIdleEnabled,
        onClockIdleMinutes = clockVm::setIdleMinutes,
        ownClientId = ownClientId,
        onOwnApp = vm::openOwnApp,
    )
}

/** The guide to linking through one's own Spotify developer app, in place of the settings list. */
@Composable
fun OwnAppPage(
    ui: SettingsUi, typed: String, onTyped: (String) -> Unit, inUse: Boolean,
    onSignIn: (String) -> Unit, onBuiltIn: () -> Unit, onCancel: () -> Unit,
) {
    Surface(Modifier.fillMaxSize(), color = MaterialTheme.colorScheme.background) {
        Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState())) {
            StripeBand()
            Column(Modifier.fillMaxWidth().padding(start = 24.dp, end = 24.dp, top = 20.dp, bottom = 32.dp)) {
                OwnAppGuide(
                    typed, onTyped, ui.error, ui.busy, onSignIn, onCancel,
                    onBuiltIn = if (inUse) onBuiltIn else null,
                )
            }
        }
    }
}

private fun Context.openSettings(intent: Intent) {
    try {
        startActivity(intent)
    } catch (_: ActivityNotFoundException) {
    }
}

@Composable
fun SettingsContent(
    ui: SettingsUi,
    info: Info?,
    developer: Boolean,
    health: List<HealthLine>,
    updates: UpdatesUi,
    nowMs: Long,
    confirmReset: Boolean,
    busyDisabled: Boolean,
    onUpdateApp: () -> Unit,
    onUpdateDisplay: () -> Unit,
    onCheck: () -> Unit,
    onRelinkSpotify: () -> Unit,
    onUnlink: () -> Unit,
    onChangeWifi: () -> Unit,
    onAskReset: () -> Unit,
    onForget: () -> Unit,
    onCancelReset: () -> Unit,
    onConfirmReset: () -> Unit,
    onDeveloper: (Boolean) -> Unit,
    /** The Phone link card is shown only when this is given. */
    phoneLink: PhoneLinkUi? = null,
    onPhoneLink: (Boolean) -> Unit = {},
    onAllowAccess: () -> Unit = {},
    onBattery: () -> Unit = {},
    /** The Clock card is shown only when this is given. */
    clock: ClockUi? = null,
    onClockEnabled: (Boolean) -> Unit = {},
    onClockFace: (String) -> Unit = {},
    onClockBrightnessDrag: (Int) -> Unit = {},
    onClockBrightnessRelease: () -> Unit = {},
    onClockHour24: (Boolean) -> Unit = {},
    onClockIdle: (Boolean) -> Unit = {},
    onClockIdleMinutes: (Int) -> Unit = {},
    /** The user's own Spotify developer app, "" for the built-in one. */
    ownClientId: String = "",
    onOwnApp: () -> Unit = {},
) {
    val enabled = !busyDisabled
    Surface(Modifier.fillMaxSize(), color = MaterialTheme.colorScheme.background) {
        Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState())) {
            StripeBand()
            Column(
                Modifier.fillMaxWidth().padding(start = 24.dp, end = 24.dp, top = 20.dp, bottom = 32.dp),
                verticalArrangement = Arrangement.spacedBy(20.dp),
            ) {
                Text("Settings", style = MaterialTheme.typography.headlineMedium)
                if (info != null || ui.spotify.isNotEmpty()) {
                    VinylCard(spacing = 6.dp) {
                        info?.let {
                            Text(it.name, style = MaterialTheme.typography.titleMedium)
                            Text(
                                "Firmware ${it.firmware}",
                                style = MaterialTheme.typography.bodyMedium,
                                color = MaterialTheme.colorScheme.onSurfaceVariant,
                            )
                        }
                        if (ui.spotify.isNotEmpty()) {
                            Text(
                                "Spotify: ${spotifyLabel(ui.spotify)}",
                                style = MaterialTheme.typography.bodyLarge,
                                modifier = Modifier.padding(top = if (info != null) 6.dp else 0.dp),
                            )
                        }
                    }
                }
                UpdatesCard(updates, nowMs, onUpdateApp, onUpdateDisplay, onCheck)
                ui.error?.let { Text(it, style = MaterialTheme.typography.bodyLarge, color = MaterialTheme.colorScheme.error) }
                ui.notice?.let { Text(it, style = MaterialTheme.typography.bodyLarge) }

                clock?.let {
                    ClockCard(
                        it, onClockEnabled, onClockFace, onClockBrightnessDrag, onClockBrightnessRelease, onClockHour24,
                        onClockIdle, onClockIdleMinutes,
                    )
                }

                VinylCard {
                    Text(
                        SpotifyApps.label(ownClientId),
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                    PrimaryPill("Re-link Spotify", onRelinkSpotify, enabled)
                    OutlinePill(
                        if (ownClientId.isEmpty()) "Use your own developer app" else "Change developer app", onOwnApp, enabled,
                    )
                    DestructivePill("Unlink Spotify", onUnlink, enabled)
                }
                VinylCard {
                    OutlinePill("Change Wi-Fi", onChangeWifi, enabled)
                    DestructivePill("Reset display", onAskReset, enabled)
                    DestructivePill("Forget this display", onForget, enabled)
                }
                phoneLink?.let { PhoneLinkCard(it, nowMs, onPhoneLink, onAllowAccess, onBattery) }
                DeveloperCard(developer, health, onDeveloper)
            }
        }
    }

    if (confirmReset) {
        val teal = LocalVinyl.current.teal
        AlertDialog(
            onDismissRequest = onCancelReset,
            title = { Text("Reset the display?") },
            text = { Text("This erases the display's Wi-Fi and Spotify details. You will need to set it up again.") },
            confirmButton = {
                TextButton(onConfirmReset, colors = ButtonDefaults.textButtonColors(contentColor = MaterialTheme.colorScheme.error)) {
                    Text("Reset", style = actionText())
                }
            },
            dismissButton = {
                TextButton(onCancelReset, colors = ButtonDefaults.textButtonColors(contentColor = teal)) {
                    Text("Cancel", style = actionText())
                }
            },
        )
    }
}

/** The developer switch, with the display's Wi-Fi and health lines under it while it is on. */
@Composable
private fun DeveloperCard(on: Boolean, health: List<HealthLine>, onChange: (Boolean) -> Unit) {
    VinylCard(spacing = 6.dp) {
        SwitchRow("Developer settings", on, onChange)
        if (!on) return@VinylCard
        if (health.isEmpty()) {
            Text(
                "Nothing from the display yet. Older firmware doesn't report its Wi-Fi and health.",
                style = MaterialTheme.typography.bodyMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
        }
        health.forEach {
            Text(
                it.text,
                style = MaterialTheme.typography.bodyMedium,
                color = if (it.error) MaterialTheme.colorScheme.error else MaterialTheme.colorScheme.onSurfaceVariant,
            )
        }
    }
}

/** Holds the screen on while an update runs, and lets go when it ends or this screen leaves. */
@Composable
private fun KeepScreenOn(on: Boolean) {
    val context = LocalContext.current
    DisposableEffect(on) {
        val window = context.findActivity()?.window
        if (on) window?.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        onDispose { if (on) window?.clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON) }
    }
}

private tailrec fun Context.findActivity(): Activity? = when (this) {
    is Activity -> this
    is ContextWrapper -> baseContext.findActivity()
    else -> null
}

private fun spotifyLabel(s: String) = when (s) {
    "linked" -> "linked"
    "needs_relink" -> "needs to be linked again"
    "not_linked" -> "not linked"
    else -> s
}
