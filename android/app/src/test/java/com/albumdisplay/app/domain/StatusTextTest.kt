package com.albumdisplay.app.domain

import com.albumdisplay.app.api.PowerState
import org.junit.Assert.assertEquals
import org.junit.Test

class StatusTextTest {
    @Test fun offBySchedule() = assertEquals("Off until 07:00", statusText(PowerState(false, "schedule", 0, "07:00"), t("23:10")))
    @Test fun onBySchedule() = assertEquals("On until 22:30", statusText(PowerState(true, "schedule", 0, "22:30"), t("12:00")))
    @Test fun scheduleNullNextChange() {
        assertEquals("On", statusText(PowerState(true, "schedule", 0, null), t("12:00")))
        assertEquals("Off", statusText(PowerState(false, "schedule", 0, null), t("12:00")))
    }
    @Test fun manualOn() = assertEquals("On for now, until 00:10", statusText(PowerState(true, "manual_on", 3600, null), t("23:10")))
    @Test fun manualOnRoundsDown() = assertEquals("On for now, until 00:09", statusText(PowerState(true, "manual_on", 3599, null), t("23:10")))
    @Test fun manualOnZeroRemainingDropsUntil() = assertEquals("On for now", statusText(PowerState(true, "manual_on", 0, null), t("23:10")))
    @Test fun manualOff() = assertEquals("Off until 07:00", statusText(PowerState(false, "manual_off", 0, "07:00"), t("23:10")))
    @Test fun manualOffNullNextChange() = assertEquals("Off", statusText(PowerState(false, "manual_off", 0, null), t("23:10")))
    @Test fun offShowingTheClock() =
        assertEquals("Off until 07:00, showing the clock", statusText(PowerState(false, "schedule", 0, "07:00"), t("23:10"), clockShowing = true))
    @Test fun clockNotSyncedIgnoresShowing() =
        assertEquals("Off until the display knows the time", statusText(PowerState(false, "clock_not_synced", 0, null), t("03:00"), clockShowing = false))
    @Test fun onShowingTheClock() =
        assertEquals("On until 22:30, showing the clock", statusText(PowerState(true, "schedule", 0, "22:30"), t("12:00"), clockShowing = true))
    @Test fun noClock() = assertEquals("Off until the display knows the time", statusText(PowerState(false, "clock_not_synced", 0, null), t("03:00")))
    @Test fun scheduleDisabledOn() = assertEquals("On (schedule off)", statusText(PowerState(true, "schedule_disabled", 0, null), t("03:00")))
    @Test fun scheduleDisabledOff() = assertEquals("Off (schedule off)", statusText(PowerState(false, "schedule_disabled", 0, null), t("03:00")))
    @Test fun unknownReasonFallsBack() {
        assertEquals("On", statusText(PowerState(true, "something_new", 0, "07:00"), t("03:00")))
        assertEquals("Off", statusText(PowerState(false, "something_new", 0, "07:00"), t("03:00")))
    }
}
