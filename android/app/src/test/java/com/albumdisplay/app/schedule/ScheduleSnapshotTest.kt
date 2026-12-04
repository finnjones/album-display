package com.albumdisplay.app.schedule

import androidx.compose.runtime.Composable
import app.cash.paparazzi.DeviceConfig
import app.cash.paparazzi.Paparazzi
import com.albumdisplay.app.api.SchedulePair
import com.albumdisplay.app.nav.BackWithBar
import com.albumdisplay.app.ui.theme.VinylTheme
import org.junit.Rule
import org.junit.Test

class ScheduleSnapshotTest {
    @get:Rule
    val paparazzi = Paparazzi(deviceConfig = DeviceConfig.PIXEL_5)

    private val base = ScheduleUi(
        enabled = true,
        everyday = SchedulePair("23:00", "07:00"),
        tzLabel = "Sydney (UTC+11)",
        loaded = true,
        busy = false,
    )
    private val weekend = base.copy(weekend = SchedulePair("00:30", "09:00"))
    private val off = base.copy(enabled = false)
    private val failed = ScheduleUi(error = "Can't reach the display", loaded = false, busy = false)
    private val loading = ScheduleUi()

    @Composable
    private fun Screen(ui: ScheduleUi) = BackWithBar({}) { ScheduleContent(ui, {}, {}, { _, _ -> }, {}, {}) }

    private fun shot(dark: Boolean, ui: ScheduleUi) = paparazzi.snapshot { VinylTheme(dark = dark) { Screen(ui) } }

    @Test fun mainLight() = shot(false, base)
    @Test fun mainDark() = shot(true, base)
    @Test fun weekendLight() = shot(false, weekend)
    @Test fun weekendDark() = shot(true, weekend)
    @Test fun disabledLight() = shot(false, off)
    @Test fun disabledDark() = shot(true, off)
    @Test fun failedLight() = shot(false, failed)
    @Test fun failedDark() = shot(true, failed)
    @Test fun loadingLight() = shot(false, loading)
}
