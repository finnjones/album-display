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

    @Test fun parsesInfoWithBoard() =
        assertEquals("esp32-s3",
            ApiJson.decodeFromString<Info>("""{"name":"AlbumDisplay-3F2A","firmware":"0.7.1","build":15,"api":1,"setUp":true,"board":"esp32-s3"}""").board)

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
        assertEquals("""{"brightness":60,"tz":"UTC0","schedule":{"enabled":true,"everyday":{"off":"22:30","on":"07:00"},"weekend":null},"clock":null}""", json)
    }

    private val clockSettingsJson =
        """{"brightness":60,"tz":"UTC0","schedule":{"enabled":true,"everyday":{"off":"22:30","on":"07:00"},"weekend":null},"clock":{"enabled":true,"brightness":8,"face":"tape","hour24":false,"idle":{"enabled":true,"minutes":15}}}"""

    @Test fun settingsWithClockRoundTrip() {
        val s = ApiJson.decodeFromString<Settings>(clockSettingsJson)
        assertEquals(ClockSettings(true, 8, "tape", false, IdleClock(true, 15)), s.clock)
        assertEquals(clockSettingsJson, ApiJson.encodeToString(s))
    }

    /** Display firmware before the clock when nothing is playing: no idle, and null goes back, which it ignores. */
    @Test fun clockWithoutIdleDecodes() {
        val c = ApiJson.decodeFromString<ClockSettings>("""{"enabled":true,"brightness":8,"face":"tape","hour24":false}""")
        assertNull(c.idle)
        assertEquals("""{"enabled":true,"brightness":8,"face":"tape","hour24":false,"idle":null}""", ApiJson.encodeToString(c))
    }

    @Test fun settingsWithoutClockDecodes() {
        val old = """{"brightness":60,"tz":"UTC0","schedule":{"enabled":true,"everyday":{"off":"22:30","on":"07:00"},"weekend":null}}"""
        val s = ApiJson.decodeFromString<Settings>(old)
        assertNull(s.clock)
        assertTrue(ApiJson.encodeToString(s).endsWith(""","clock":null}"""))
    }

    @Test fun stateClockShowingDefaultsFalse() {
        val head = """{"power":{"on":false,"reason":"schedule","manualOnRemainingS":0,"nextChange":"07:00"},"brightness":60,"cover":null,"spotify":"linked","clockSynced":true,"lastError":"""""
        assertEquals(false, ApiJson.decodeFromString<DisplayState>(head + "}").clockShowing)
        assertEquals(true, ApiJson.decodeFromString<DisplayState>(head + ""","clockShowing":true}""").clockShowing)
    }

    private val wifiJson = """{"rssi":-71,"quality":"fair","bssid":"aa:bb:cc:dd:ee:ff","channel":6,"drops":2,"rejoins":1,"lastDrop":"beacon_timeout","sinceOkS":3,"probeOk":true}"""
    // Open object: tests append more members (or just "}").
    private val stateHead = """{"power":{"on":false,"reason":"schedule","manualOnRemainingS":0,"nextChange":"07:00"},"brightness":60,"cover":null,"spotify":"linked","clockSynced":true,"lastError":""" + "\"\""

    @Test fun parsesStateWithWifiHealth() {
        val s = ApiJson.decodeFromString<DisplayState>(
            """$stateHead,"wifi":$wifiJson,"uptimeS":11520,"lastReset":"power_on","heap":{"free":41000,"largest":30000,"minFree":21000},"poll":{"ok":5123,"failed":17,"opened":5140,"reused":0}}""")
        assertEquals(WifiState(-71, "fair", "aa:bb:cc:dd:ee:ff", 6, 2, 1, "beacon_timeout", 3L, true), s.wifi)
        assertEquals(11520L, s.uptimeS)
        assertEquals("power_on", s.lastReset)
        assertEquals(HeapState(41000, 30000, 21000), s.heap)
        assertEquals(PollStats(5123, 17, 5140, 0), s.poll)
    }

    @Test fun oldStateParsesWithNullWifi() {
        val s = ApiJson.decodeFromString<DisplayState>("$stateHead}")
        assertNull(s.wifi); assertNull(s.uptimeS); assertNull(s.lastReset); assertNull(s.heap); assertNull(s.poll)
        assertNull(s.spotifyLimit)
    }

    @Test fun parsesSpotifyLimit() {
        val s = ApiJson.decodeFromString<DisplayState>(
            """$stateHead,"spotifyLimit":{"mode":"held","holdS":17866,"lastReason":"quota","lastRetryAfterS":17867,"lastAgoS":1,"hits":1,"lastHour":3,"lastDay":980,"later":true}}""")
        assertEquals(SpotifyLimit("held", 17866, "quota", 17867, 1, 1, 3, 980), s.spotifyLimit)
        val none = ApiJson.decodeFromString<DisplayState>(
            """$stateHead,"spotifyLimit":{"mode":"normal","holdS":0,"lastReason":"","lastRetryAfterS":0,"lastAgoS":null,"hits":0,"lastHour":0,"lastDay":0}}""")
        assertEquals(SpotifyLimit(), none.spotifyLimit)
    }

    @Test fun parsesPhoneLink() {
        val s = ApiJson.decodeFromString<DisplayState>(
            """$stateHead,"phoneLink":{"live":true,"lastS":12,"messages":34,"pictures":1,"later":1}}""")
        assertEquals(PhoneLinkStats(true, 12, 34, 1), s.phoneLink)
        val idle = ApiJson.decodeFromString<DisplayState>(
            """$stateHead,"phoneLink":{"live":false,"lastS":null,"messages":0,"pictures":0}}""")
        assertEquals(PhoneLinkStats(), idle.phoneLink)
        assertNull(ApiJson.decodeFromString<DisplayState>("$stateHead}").phoneLink)
    }

    @Test fun parsesPhoneLinkStanding() {
        val s = ApiJson.decodeFromString<DisplayState>(
            """$stateHead,"phoneLink":{"live":true,"lastS":12,"messages":34,"pictures":1,"standing":"watched","remote":true,"missedEnds":2,"overruled":1}}""")
        assertEquals(PhoneLinkStats(true, 12, 34, 1, "watched", true, 2, 1), s.phoneLink)
        val old = ApiJson.decodeFromString<DisplayState>(
            """$stateHead,"phoneLink":{"live":true,"lastS":12,"messages":34,"pictures":1}}""")
        assertEquals(PhoneLinkStats(true, 12, 34, 1, "", false, 0, 0), old.phoneLink)
    }

    @Test fun wifiWithNullRssiAndSinceOk() {
        val s = ApiJson.decodeFromString<DisplayState>(
            """$stateHead,"wifi":{"rssi":null,"quality":"","bssid":"","channel":0,"drops":0,"rejoins":0,"lastDrop":"","sinceOkS":null,"probeOk":false}}""")
        assertEquals(WifiState(null, "", "", 0, 0, 0, "", null, false), s.wifi)
        assertNull(s.wifi!!.rssi); assertNull(s.wifi!!.sinceOkS)
    }

    @Test fun parsesInfoWithRssi() {
        val head = """{"name":"AlbumDisplay-3F2A","firmware":"0.2.0","api":1,"setUp":true,"build":2"""
        assertEquals(-71, ApiJson.decodeFromString<Info>("$head,\"rssi\":-71}").rssi)
        assertNull(ApiJson.decodeFromString<Info>("$head}").rssi)
    }

    @Test fun parsesHistoryWithNulls() {
        val h = ApiJson.decodeFromString<WifiHistory>("""{"minutes":120,"rssiMin":[-70,-71,null,-88],"ok":[true,true,false,null]}""")
        assertEquals(120, h.minutes)
        assertEquals(listOf(-70, -71, null, -88), h.rssiMin)
        assertEquals(listOf(true, true, false, null), h.ok)
    }
}
