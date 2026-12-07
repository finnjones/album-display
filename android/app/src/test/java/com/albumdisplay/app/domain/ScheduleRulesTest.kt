package com.albumdisplay.app.domain

import com.albumdisplay.app.api.Schedule
import com.albumdisplay.app.api.SchedulePair
import java.time.LocalTime
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

fun t(hhmm: String): LocalTime = LocalTime.parse(hhmm)

class ScheduleRulesTest {
    @Test fun validPairs() {
        assertTrue(pairValid(t("22:30"), t("07:00")))
        assertTrue(pairValid(t("00:30"), t("07:00")))
        assertFalse(pairValid(t("07:00"), t("13:00")))
        assertFalse(pairValid(t("22:30"), t("22:30")))
    }
    @Test fun noonBoundary() {
        // rel(12:00)=00:00, rel(11:59)=23:59
        assertTrue(pairValid(t("12:00"), t("11:59")))
        assertFalse(pairValid(t("11:59"), t("12:00")))
    }
    @Test fun defaults() =
        assertEquals(Schedule(true, SchedulePair("22:30", "07:00"), null), defaultSchedule())
}
