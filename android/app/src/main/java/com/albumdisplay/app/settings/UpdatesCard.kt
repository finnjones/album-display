package com.albumdisplay.app.settings

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.width
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import com.albumdisplay.app.ui.theme.LocalVinyl
import com.albumdisplay.app.ui.vinyl.OutlinePill
import com.albumdisplay.app.ui.vinyl.PrimaryPill
import com.albumdisplay.app.ui.vinyl.VinylCard
import com.albumdisplay.app.update.AppUpdate
import com.albumdisplay.app.update.DisplayUpdate

/**
 * The Updates section of Settings. A pure function of its parameters: [nowMs] is passed in so the
 * "Checked ... ago" line is stable in snapshots.
 */
@Composable
fun UpdatesCard(
    ui: UpdatesUi,
    nowMs: Long,
    onUpdateApp: () -> Unit,
    onUpdateDisplay: () -> Unit,
    onCheck: () -> Unit,
) {
    val enabled = !ui.busy
    VinylCard(spacing = 10.dp) {
        Text("Updates", style = MaterialTheme.typography.titleMedium)
        VersionRow("App", ui.appVersion, appStatus(ui))
        VersionRow("Display", ui.displayVersion ?: "—", displayStatus(ui))
        phaseText(ui.phase)?.let { line ->
            Text(line, style = MaterialTheme.typography.bodyLarge)
            val fraction = phaseFraction(ui.phase)
            val teal = LocalVinyl.current.teal
            val bar = Modifier.fillMaxWidth()
            if (fraction == null) {
                LinearProgressIndicator(bar, color = teal, trackColor = LocalVinyl.current.track)
            } else {
                LinearProgressIndicator({ fraction }, bar, color = teal, trackColor = LocalVinyl.current.track)
            }
        }
        ui.message?.let { Text(it, style = MaterialTheme.typography.bodyLarge) }
        ui.error?.let { Text(it, style = MaterialTheme.typography.bodyLarge, color = MaterialTheme.colorScheme.error) }
        if (ui.app == AppUpdate.Available) PrimaryPill("Update app", onUpdateApp, enabled)
        if (ui.display == DisplayUpdate.Available) PrimaryPill("Update display", onUpdateDisplay, enabled)
        Text(
            checkedText(ui.checkedAtMs, nowMs),
            style = MaterialTheme.typography.bodyMedium,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
        OutlinePill("Check now", onCheck, enabled)
    }
}

@Composable
private fun VersionRow(label: String, version: String, status: String?) {
    Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(12.dp), verticalAlignment = Alignment.Top) {
        Text(label, style = MaterialTheme.typography.bodyLarge, modifier = Modifier.width(68.dp))
        Text(version, style = MaterialTheme.typography.bodyLarge)
        if (status != null) {
            Text(
                status,
                style = MaterialTheme.typography.bodyMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
                textAlign = TextAlign.End,
                modifier = Modifier.weight(1f),
            )
        }
    }
}

/** Not checked yet (null) shows no status; a release this app cannot read counts as "Newer version available". */
internal fun appStatus(ui: UpdatesUi): String? = when (ui.app) {
    null -> null
    AppUpdate.UpToDate -> "Up to date"
    AppUpdate.Available -> if (ui.latestApp == null) "Newer version available" else "${ui.latestApp} available"
}

internal fun displayStatus(ui: UpdatesUi): String? = when (ui.display) {
    DisplayUpdate.Unknown -> "Not connected"
    DisplayUpdate.UpToDate -> "Up to date"
    DisplayUpdate.Available -> "${ui.latestDisplay} available"
    DisplayUpdate.NeedsCable -> UpdateMessages.NEEDS_CABLE
    DisplayUpdate.NotInRelease -> UpdateMessages.NOT_IN_RELEASE
}

/** The line above the progress bar, or null when nothing is running. */
internal fun phaseText(phase: UpdatePhase): String? = when (phase) {
    UpdatePhase.Idle -> null
    UpdatePhase.Checking -> "Checking…"
    is UpdatePhase.Downloading ->
        (if (phase.what == UpdatePhase.WHAT_APP) "Downloading the app…" else "Downloading the display update…") +
            " ${percent(phase.fraction)}"
    is UpdatePhase.Sending -> "Sending to the display… ${percent(phase.fraction)}"
    UpdatePhase.Restarting -> "The display is restarting…"
}

/** Null means an indeterminate bar. */
internal fun phaseFraction(phase: UpdatePhase): Float? = when (phase) {
    is UpdatePhase.Downloading -> phase.fraction.coerceIn(0f, 1f)
    is UpdatePhase.Sending -> phase.fraction.coerceIn(0f, 1f)
    else -> null
}

/** Rounded down to a whole percent; the small nudge keeps float noise (0.43f * 100 = 42.999..) from costing a point. */
internal fun percent(fraction: Float): String = "${(fraction.coerceIn(0f, 1f) * 100f + 0.0005f).toInt()}%"

/** "just now", "2 minutes ago", "1 hour ago", or "Not checked yet" when [checkedAtMs] is null. */
internal fun timeAgo(checkedAtMs: Long?, nowMs: Long): String {
    if (checkedAtMs == null) return "Not checked yet"
    val minutes = ((nowMs - checkedAtMs) / 60_000L).coerceAtLeast(0L)
    return when {
        minutes < 1 -> "just now"
        minutes < 60 -> if (minutes == 1L) "1 minute ago" else "$minutes minutes ago"
        else -> (minutes / 60).let { if (it == 1L) "1 hour ago" else "$it hours ago" }
    }
}

internal fun checkedText(checkedAtMs: Long?, nowMs: Long): String =
    if (checkedAtMs == null) timeAgo(null, nowMs) else "Checked ${timeAgo(checkedAtMs, nowMs)}"
