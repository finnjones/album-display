package com.albumdisplay.app.settings

import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import com.albumdisplay.app.ui.vinyl.OutlinePill
import com.albumdisplay.app.ui.vinyl.SwitchRow
import com.albumdisplay.app.ui.vinyl.VinylCard
import androidx.compose.ui.unit.dp

/** Off: the switch is off. NeedsAccess: on, but notification access is not granted. Working: on and listening. */
sealed interface PhoneLinkStatus {
    data object Off : PhoneLinkStatus
    data object NeedsAccess : PhoneLinkStatus
    data class Working(val lastSentMs: Long?) : PhoneLinkStatus
}

data class PhoneLinkUi(val status: PhoneLinkStatus, val batteryOptimised: Boolean)

/** "Working, last sent 12 s ago": whole seconds under a minute, then minutes under an hour, then hours. */
fun phoneLinkStatusText(status: PhoneLinkStatus, nowMs: Long): String = when (status) {
    PhoneLinkStatus.Off -> "Off"
    PhoneLinkStatus.NeedsAccess -> "Needs notification access"
    is PhoneLinkStatus.Working -> {
        val last = status.lastSentMs
        if (last == null) {
            "Working, nothing sent yet"
        } else {
            val s = maxOf(0L, (nowMs - last) / 1000)
            "Working, last sent " + when {
                s < 60 -> "$s s ago"
                s < 3600 -> "${s / 60} min ago"
                else -> "${s / 3600} h ago"
            }
        }
    }
}

object PhoneLinkText {
    const val TITLE = "Phone link"
    const val BODY = "Your phone tells the display when the song changes, so covers change within a couple of seconds " +
        "and the display asks Spotify far less. Needs notification access; nothing leaves your home Wi-Fi."
    const val ALLOW_ACCESS = "Allow notification access"
    const val BATTERY = "Battery: set to Unrestricted"
}

/** The Phone link section of Settings. A pure function of its parameters; [nowMs] is passed in so snapshots are stable. */
@Composable
fun PhoneLinkCard(
    ui: PhoneLinkUi,
    nowMs: Long,
    onSwitch: (Boolean) -> Unit,
    onAllowAccess: () -> Unit,
    onBattery: () -> Unit,
) {
    VinylCard(spacing = 10.dp) {
        SwitchRow(PhoneLinkText.TITLE, ui.status != PhoneLinkStatus.Off, onSwitch)
        Text(PhoneLinkText.BODY, style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
        Text(
            phoneLinkStatusText(ui.status, nowMs),
            style = MaterialTheme.typography.bodyLarge,
            color = if (ui.status == PhoneLinkStatus.NeedsAccess) MaterialTheme.colorScheme.error else MaterialTheme.colorScheme.onSurface,
        )
        if (ui.status == PhoneLinkStatus.NeedsAccess) OutlinePill(PhoneLinkText.ALLOW_ACCESS, onAllowAccess)
        if (ui.batteryOptimised) OutlinePill(PhoneLinkText.BATTERY, onBattery)
    }
}
