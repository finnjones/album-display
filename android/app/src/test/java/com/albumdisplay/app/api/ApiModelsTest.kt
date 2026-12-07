package com.albumdisplay.app.api

import kotlinx.serialization.encodeToString
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class ApiModelsTest {
    @Test fun parsesInfo() =
        assertEquals(Info("AlbumDisplay-3F2A", "0.1.0", 1, true),
            ApiJson.decodeFromString<Info>("""{"name":"AlbumDisplay-3F2A","firmware":"0.1.0","api":1,"setUp":true}"""))

    @Test fun parsesInfoWithBuild() =
        assertEquals(Info("AlbumDisplay-3F2A", "0.2.0", 1, true, 2),
            ApiJson.decodeFromString<Info>("""{"name":"AlbumDisplay-3F2A","firmware":"0.2.0","api":1,"setUp":true,"build":2}"""))

    @Test fun infoWithoutBuildHasNullBuild() =
        assertNull(ApiJson.decodeFromString<Info>("""{"name":"AlbumDisplay-3F2A","firmware":"0.1.0","api":1,"setUp":true}""").build)

    @Test fun parsesFullState() {
        val s = ApiJson.decodeFromString<DisplayState>(
            """{"power":{"on":false,"reason":"schedule","manualOnRemainingS":0,"nextChange":"07:00"},"brightness":60,"cover":{"id":"x","title":"T"},"spotify":"linked","clockSynced":true,"lastError":""}""")
        assertEquals(PowerState(false, "schedule", 0, "07:00"), s.power)
        assertEquals(60, s.brightness)
        assertEquals(Cover("x", "T"), s.cover)
        assertEquals("linked", s.spotify)
        assertTrue(s.clockSynced)
        assertEquals("", s.lastError)
    }

    @Test fun parsesNullsAndUnknowns() {
        val s = ApiJson.decodeFromString<DisplayState>(
            """{"power":{"on":true,"reason":"future_reason","manualOnRemainingS":5,"nextChange":null,"extra":1},"brightness":0,"cover":null,"spotify":"needs_relink","clockSynced":false,"lastError":"spotify_link_save_failed","newField":[1]}""")
        assertNull(s.power.nextChange)
        assertNull(s.cover)
        assertEquals("spotify_link_save_failed", s.lastError)
        assertEquals("future_reason", s.power.reason)
    }

    @Test fun unknownLastErrorAndSpotifyDoNotCrash() {
        val s = ApiJson.decodeFromString<DisplayState>(
            """{"power":{"on":true,"reason":"schedule","manualOnRemainingS":0,"nextChange":null},"brightness":1,"cover":null,"spotify":"brand_new","clockSynced":true,"lastError":"spotify_unreachable"}""")
        assertEquals("spotify_unreachable", s.lastError)
        assertEquals("brand_new", s.spotify)
    }

    @Test fun parsesSettings() {
        val s = ApiJson.decodeFromString<Settings>(
            """{"brightness":60,"tz":"AEST-10AEDT,M10.1.0,M4.1.0/3","schedule":{"enabled":true,"everyday":{"off":"22:30","on":"07:00"},"weekend":null}}""")
        assertEquals(Settings(60, "AEST-10AEDT,M10.1.0,M4.1.0/3", Schedule(true, SchedulePair("22:30", "07:00"), null)), s)
    }

    @Test fun settingsEncodesFullShapeWithNullWeekend() {
        val json = ApiJson.encodeToString(Settings(60, "UTC0", Schedule(true, SchedulePair("22:30", "07:00"), null)))
        assertEquals("""{"brightness":60,"tz":"UTC0","schedule":{"enabled":true,"everyday":{"off":"22:30","on":"07:00"},"weekend":null}}""", json)
    }
}
