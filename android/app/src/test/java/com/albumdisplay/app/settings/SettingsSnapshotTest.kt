package com.albumdisplay.app.settings

import androidx.compose.runtime.Composable
import app.cash.paparazzi.DeviceConfig
import app.cash.paparazzi.Paparazzi
import com.albumdisplay.app.api.IdleClock
import com.albumdisplay.app.api.Info
import com.albumdisplay.app.domain.HealthLine
import com.albumdisplay.app.nav.BackWithBar
import com.albumdisplay.app.ui.theme.VinylTheme
import com.albumdisplay.app.update.AppUpdate
import com.albumdisplay.app.update.DisplayUpdate
import org.junit.Rule
import org.junit.Test

private const val OWN_ID = "0123456789abcdef0123456789abcdef"

class SettingsSnapshotTest {
    @get:Rule
    val paparazzi = Paparazzi(deviceConfig = DeviceConfig.PIXEL_5)

    private val info = Info(name = "AlbumDisplay-4F2A", firmware = "1.4.0", api = 2, setUp = true)
    private val linked = SettingsUi(spotify = "linked")
    private val relink = SettingsUi(spotify = "needs_relink", error = "Spotify needs to be linked again.")
    private val busy = SettingsUi(spotify = "linked", busy = true, notice = "Unlinking Spotify...")

    private val healthLines = listOf(
        HealthLine("Wi-Fi signal -71 dBm (fair) · channel 6"),
        HealthLine("Dropped 2 times since power-on"),
        HealthLine("Last 2 hours: weakest -88 dBm · longest gap 6 min, 20 min ago"),
        HealthLine("Running for 3 h 12 min · last start: power on"),
        HealthLine("Memory free 41 KB, lowest 21 KB · Spotify checks 5123 ok, 17 failed, 0 reused"),
    )
    private val brownoutLines = healthLines.dropLast(2) + listOf(
        HealthLine("Running for 5 min · last start: power dip, Wi-Fi on reduced power until restarted", error = true),
        healthLines.last(),
    )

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
    private fun Screen(
        ui: SettingsUi,
        info: Info?,
        updates: UpdatesUi,
        confirm: Boolean = false,
        developer: Boolean = false,
        health: List<HealthLine> = emptyList(),
        phoneLink: PhoneLinkUi? = null,
        clock: ClockUi? = null,
        ownClientId: String = "",
    ) = BackWithBar({}) {
        SettingsContent(
            ui, info, developer, health, updates, now, confirm, ui.busy, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {},
            phoneLink = phoneLink,
            clock = clock,
            ownClientId = ownClientId,
        )
    }

    private fun shot(
        dark: Boolean,
        ui: SettingsUi,
        info: Info? = this.info,
        updates: UpdatesUi = upToDate,
        confirm: Boolean = false,
    ) = paparazzi.snapshot { VinylTheme(dark = dark) { Screen(ui, info, updates, confirm) } }

    /** A tall screen, so the developer card at the bottom is in the picture. */
    private fun tall(dark: Boolean, developer: Boolean, health: List<HealthLine>) {
        paparazzi.unsafeUpdateConfig(DeviceConfig.PIXEL_5.copy(screenHeight = 4200))
        paparazzi.snapshot {
            VinylTheme(dark = dark) { Screen(linked, info, upToDate, developer = developer, health = health) }
        }
    }

    /** A tall screen, so the Phone link card above the developer card is in the picture. */
    private fun phone(dark: Boolean, card: PhoneLinkUi) {
        paparazzi.unsafeUpdateConfig(DeviceConfig.PIXEL_5.copy(screenHeight = 4200))
        paparazzi.snapshot {
            VinylTheme(dark = dark) { Screen(linked, info, upToDate, phoneLink = card) }
        }
    }

    /** A tall screen, so the Clock card between the notice and the Re-link card is in the picture. */
    private fun clockShot(dark: Boolean, card: ClockUi) {
        paparazzi.unsafeUpdateConfig(DeviceConfig.PIXEL_5.copy(screenHeight = 4200))
        paparazzi.snapshot {
            VinylTheme(dark = dark) { Screen(linked, info, upToDate, clock = card) }
        }
    }

    private fun ownApp(dark: Boolean, ui: SettingsUi) {
        paparazzi.unsafeUpdateConfig(DeviceConfig.PIXEL_5.copy(screenHeight = 3000))
        paparazzi.snapshot { VinylTheme(dark = dark) { BackWithBar({}) { OwnAppPage(ui, OWN_ID, {}, true, {}, {}, {}) } } }
    }

    @Test fun ownAppGuideLight() = ownApp(false, linked)
    @Test fun ownAppGuideBusyDark() = ownApp(true, linked.copy(busy = true))
    @Test fun ownAppInUseLight() {
        paparazzi.unsafeUpdateConfig(DeviceConfig.PIXEL_5.copy(screenHeight = 4200))
        paparazzi.snapshot { VinylTheme(dark = false) { Screen(linked, info, upToDate, ownClientId = OWN_ID) } }
    }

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

    /** Lines left from an earlier look stay hidden while the switch is off. */
    @Test fun developerOffLight() = tall(false, developer = false, healthLines)
    @Test fun developerOnLight() = tall(false, developer = true, healthLines)
    @Test fun developerOnDark() = tall(true, developer = true, healthLines)
    @Test fun developerBrownoutLight() = tall(false, developer = true, brownoutLines)
    @Test fun developerNothingYetLight() = tall(false, developer = true, emptyList())

    @Test fun phoneLinkOffLight() = phone(false, PhoneLinkUi(PhoneLinkStatus.Off, batteryOptimised = false))
    @Test fun phoneLinkNeedsAccessLight() = phone(false, PhoneLinkUi(PhoneLinkStatus.NeedsAccess, batteryOptimised = true))
    @Test fun phoneLinkWorkingLight() = phone(false, PhoneLinkUi(PhoneLinkStatus.Working(now - 12_000), batteryOptimised = false))
    @Test fun phoneLinkWorkingBatteryDark() = phone(true, PhoneLinkUi(PhoneLinkStatus.Working(now - 12_000), batteryOptimised = true))

    private val clockOn = ClockUi(true, "tape", 30, true, idle = IdleClock(true, 15))
    @Test fun clockOffLight() = clockShot(false, ClockUi(false, "flip", 8, false, idle = IdleClock(false, 5)))
    /** Display firmware that has only the clock when off. */
    @Test fun clockWithoutIdleLight() = clockShot(false, ClockUi(true, "flip", 8, false))
    @Test fun clockOnLight() = clockShot(false, clockOn)
    @Test fun clockOnDark() = clockShot(true, clockOn)
    @Test fun clockErrorLight() = clockShot(false, clockOn.copy(error = SettingsMessages.UNREACHABLE))
}
