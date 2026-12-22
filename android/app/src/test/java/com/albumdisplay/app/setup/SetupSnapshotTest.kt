package com.albumdisplay.app.setup

import androidx.compose.runtime.Composable
import app.cash.paparazzi.DeviceConfig
import app.cash.paparazzi.Paparazzi
import com.albumdisplay.app.api.Schedule
import com.albumdisplay.app.api.SchedulePair
import com.albumdisplay.app.ui.theme.VinylTheme
import org.junit.Rule
import org.junit.Test

class SetupSnapshotTest {
    @get:Rule
    val paparazzi = Paparazzi(deviceConfig = DeviceConfig.PIXEL_5)

    private fun shot(dark: Boolean, content: @Composable () -> Unit) =
        paparazzi.snapshot { VinylTheme(dark = dark) { content() } }

    /** A tall screen, so all of a long step is in the picture. */
    private fun tall(dark: Boolean, content: @Composable () -> Unit) {
        paparazzi.unsafeUpdateConfig(DeviceConfig.PIXEL_5.copy(screenHeight = 3000))
        shot(dark, content)
    }

    @Composable
    private fun Label(s: SetupStep.EnterLabel, wifiOnly: Boolean = false) =
        EnterLabelContent(s, {}, {}, { _, _, _ -> }, {}, {}, wifiOnly)

    private val typedWithError = SetupStep.EnterLabel(
        error = SetupMessages.JOIN_REFUSED,
        showNameField = true,
        showTypedFields = true,
    )
    private val locationOff = SetupStep.EnterLabel(
        error = SetupMessages.LOCATION_OFF,
        locationOff = true,
        showTypedFields = true,
    )
    private val wifi = SetupStep.PickWifi(listOf("Kitchen 2.4", "Lounge mesh", "Next door"))
    private val schedule = SetupStep.ScheduleConfirm(SCHEDULE)

    @Test fun enterLabelLight() = shot(false) { Label(SetupStep.EnterLabel()) }
    @Test fun enterLabelDark() = shot(true) { Label(SetupStep.EnterLabel()) }
    @Test fun enterLabelTypedErrorLight() = shot(false) { Label(typedWithError) }
    @Test fun enterLabelTypedErrorDark() = shot(true) { Label(typedWithError) }
    @Test fun enterLabelLocationOffLight() = shot(false) { Label(locationOff) }
    @Test fun enterLabelLocationOffDark() = shot(true) { Label(locationOff) }
    @Test fun enterLabelWifiOnlyLight() = shot(false) { Label(SetupStep.EnterLabel(), wifiOnly = true) }
    @Test fun enterLabelWifiOnlyDark() = shot(true) { Label(SetupStep.EnterLabel(), wifiOnly = true) }
    @Test fun enterLabelWifiOnlyTypedLight() = shot(false) { Label(SetupStep.EnterLabel(showTypedFields = true), wifiOnly = true) }
    @Test fun pickWifiLight() = shot(false) { PickWifiContent(wifi) { _, _ -> } }
    @Test fun pickWifiDark() = shot(true) { PickWifiContent(wifi) { _, _ -> } }
    @Test fun findingErrorLight() = shot(false) { FindingDisplayContent(SetupStep.FindingDisplay(SetupMessages.NOT_FOUND), {}, {}) }
    @Test fun findingErrorDark() = shot(true) { FindingDisplayContent(SetupStep.FindingDisplay(SetupMessages.NOT_FOUND), {}, {}) }
    @Test fun signInLight() = shot(false) { SignInContent(SetupStep.SignIn(), {}, {}, {}) }
    @Test fun signInDark() = shot(true) { SignInContent(SetupStep.SignIn(), {}, {}, {}) }
    @Test fun ownAppLight() = tall(false) { OwnAppContent(SetupStep.SignIn(), "", {}, {}, {}) }
    @Test fun ownAppErrorDark() = tall(true) { OwnAppContent(SetupStep.SignIn(SetupMessages.SIGNIN_DIDNT_FINISH), "0123456789abcdef0123456789abcdef", {}, {}, {}) }
    @Test fun scheduleConfirmLight() = shot(false) { ScheduleConfirmContent(schedule) {} }
    @Test fun scheduleConfirmDark() = shot(true) { ScheduleConfirmContent(schedule) {} }
    @Test fun busyLight() = shot(false) { BusyContent("Connecting to the display…") {} }
    @Test fun busyDark() = shot(true) { BusyContent("Connecting to the display…") {} }

    private companion object {
        val SCHEDULE = Schedule(enabled = true, everyday = SchedulePair(off = "23:00", on = "07:00"), weekend = null)
    }
}
