package com.albumdisplay.app.settings

import androidx.compose.runtime.Composable
import app.cash.paparazzi.DeviceConfig
import app.cash.paparazzi.Paparazzi
import com.albumdisplay.app.api.Info
import com.albumdisplay.app.nav.BackWithBar
import com.albumdisplay.app.ui.theme.VinylTheme
import org.junit.Rule
import org.junit.Test

class SettingsSnapshotTest {
    @get:Rule
    val paparazzi = Paparazzi(deviceConfig = DeviceConfig.PIXEL_5)

    private val info = Info(name = "AlbumDisplay-4F2A", firmware = "1.4.0", api = 2, setUp = true)
    private val linked = SettingsUi(spotify = "linked")
    private val relink = SettingsUi(spotify = "needs_relink", error = "Spotify needs to be linked again.")
    private val busy = SettingsUi(spotify = "linked", busy = true, notice = "Unlinking Spotify...")

    @Composable
    private fun Screen(ui: SettingsUi, info: Info?, confirm: Boolean = false) = BackWithBar({}) {
        SettingsContent(ui, info, confirm, ui.busy, {}, {}, {}, {}, {}, {}, {})
    }

    private fun shot(dark: Boolean, ui: SettingsUi, info: Info? = this.info, confirm: Boolean = false) =
        paparazzi.snapshot { VinylTheme(dark = dark) { Screen(ui, info, confirm) } }

    @Test fun mainLight() = shot(false, linked)
    @Test fun mainDark() = shot(true, linked)
    @Test fun relinkLight() = shot(false, relink)
    @Test fun relinkDark() = shot(true, relink)
    @Test fun busyLight() = shot(false, busy)
    @Test fun bareLight() = shot(false, SettingsUi(), info = null)
}
