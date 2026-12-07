package com.albumdisplay.app.settings

import androidx.compose.runtime.Composable
import app.cash.paparazzi.DeviceConfig
import app.cash.paparazzi.Paparazzi
import com.albumdisplay.app.api.Info
import com.albumdisplay.app.nav.BackWithBar
import com.albumdisplay.app.ui.theme.VinylTheme
import com.albumdisplay.app.update.AppUpdate
import com.albumdisplay.app.update.DisplayUpdate
import org.junit.Rule
import org.junit.Test

class SettingsSnapshotTest {
    @get:Rule
    val paparazzi = Paparazzi(deviceConfig = DeviceConfig.PIXEL_5)

    private val info = Info(name = "AlbumDisplay-4F2A", firmware = "1.4.0", api = 2, setUp = true)
    private val linked = SettingsUi(spotify = "linked")
    private val relink = SettingsUi(spotify = "needs_relink", error = "Spotify needs to be linked again.")
    private val busy = SettingsUi(spotify = "linked", busy = true, notice = "Unlinking Spotify...")

    private val now = 10_000_000L
    private val upToDate = UpdatesUi(
        appVersion = "0.2.0", latestApp = "0.2.0", app = AppUpdate.UpToDate,
        displayVersion = "0.2.0", latestDisplay = "0.2.0", display = DisplayUpdate.UpToDate,
        checkedAtMs = now - 5_000,
    )
    private val available = upToDate.copy(
        latestApp = "0.2.1", app = AppUpdate.Available,
        latestDisplay = "0.2.1", display = DisplayUpdate.Available,
        checkedAtMs = now - 2 * 60_000,
    )
    private val downloading = available.copy(phase = UpdatePhase.Downloading(UpdatePhase.WHAT_APP, 0.43f))
    private val sending = available.copy(phase = UpdatePhase.Sending(0.43f))
    private val restarting = available.copy(phase = UpdatePhase.Restarting)
    private val failed = available.copy(error = UpdateMessages.SEND_FAILED)
    private val needsCable = available.copy(
        latestApp = "0.2.0", app = AppUpdate.UpToDate, display = DisplayUpdate.NeedsCable, displayVersion = "0.1.0"
    )
    private val notConnected = upToDate.copy(displayVersion = null, display = DisplayUpdate.Unknown)

    @Composable
    private fun Screen(ui: SettingsUi, info: Info?, updates: UpdatesUi, confirm: Boolean = false) = BackWithBar({}) {
        SettingsContent(ui, info, updates, now, confirm, ui.busy, {}, {}, {}, {}, {}, {}, {}, {}, {}, {})
    }

    private fun shot(
        dark: Boolean,
        ui: SettingsUi,
        info: Info? = this.info,
        updates: UpdatesUi = upToDate,
        confirm: Boolean = false,
    ) = paparazzi.snapshot { VinylTheme(dark = dark) { Screen(ui, info, updates, confirm) } }

    @Test fun mainLight() = shot(false, linked)
    @Test fun mainDark() = shot(true, linked)
    @Test fun relinkLight() = shot(false, relink)
    @Test fun relinkDark() = shot(true, relink)
    @Test fun busyLight() = shot(false, busy)
    @Test fun bareLight() = shot(false, SettingsUi(), info = null)

    @Test fun updatesAvailableLight() = shot(false, linked, updates = available)
    @Test fun updatesAvailableDark() = shot(true, linked, updates = available)
    @Test fun updatesUpToDateLight() = shot(false, linked, updates = upToDate)
    @Test fun updatesDownloadingLight() = shot(false, linked, updates = downloading)
    @Test fun updatesSendingLight() = shot(false, linked, updates = sending)
    @Test fun updatesRestartingLight() = shot(false, linked, updates = restarting)
    @Test fun updatesErrorLight() = shot(false, linked, updates = failed)
    @Test fun updatesNeedsCableLight() = shot(false, linked, updates = needsCable)
    @Test fun updatesNotConnectedLight() = shot(false, linked, updates = notConnected)
}
