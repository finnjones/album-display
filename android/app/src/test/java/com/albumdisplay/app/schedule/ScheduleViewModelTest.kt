package com.albumdisplay.app.schedule

import com.albumdisplay.app.api.ApiJson
import com.albumdisplay.app.api.DisplayApi
import com.albumdisplay.app.api.ClockSettings
import com.albumdisplay.app.api.Settings
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withTimeout
import okhttp3.OkHttpClient
import okhttp3.mockwebserver.Dispatcher
import okhttp3.mockwebserver.MockResponse
import okhttp3.mockwebserver.MockWebServer
import okhttp3.mockwebserver.RecordedRequest
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import java.time.LocalTime
import java.util.TimeZone

class ScheduleViewModelTest {
    private lateinit var server: MockWebServer
    private val requests = java.util.concurrent.CopyOnWriteArrayList<RecordedRequest>()
    private val created = mutableListOf<ScheduleViewModel>()
    private val savedZone = TimeZone.getDefault()

    @Volatile private var brightness = 33
    @Volatile private var settingsStatus = 200
    @Volatile private var putStatus = 204
    @Volatile private var clockMember = ""
    @Volatile private var weekendJson = """{"off":"23:30","on":"08:00"}"""

    @Before fun setUp() {
        server = MockWebServer()
        server.dispatcher = object : Dispatcher() {
            override fun dispatch(request: RecordedRequest): MockResponse {
                requests += request
                return when ("${request.method} ${request.path}") {
                    "GET /settings" ->
                        if (settingsStatus != 200) MockResponse().setResponseCode(settingsStatus)
                        else MockResponse().setBody(
                            """{"brightness":$brightness,"tz":"UTC0","schedule":{"enabled":false,"everyday":{"off":"22:00","on":"07:00"},"weekend":$weekendJson}$clockMember}""",
                        )
                    "PUT /settings" -> MockResponse().setResponseCode(putStatus)
                    else -> MockResponse().setResponseCode(404)
                }
            }
        }
        server.start()
    }

    @After fun tearDown() {
        TimeZone.setDefault(savedZone)
        created.forEach { runCatching { it.onClearedForTest() } }
        runCatching { server.shutdown() }
    }

    private fun ScheduleViewModel.onClearedForTest() {
        ScheduleViewModel::class.java.getDeclaredMethod("onCleared").apply { isAccessible = true }.invoke(this)
    }

    private fun vm(): ScheduleViewModel {
        val api = DisplayApi(DisplayApi.baseUrl("${server.hostName}:${server.port}"), "k", OkHttpClient())
        return ScheduleViewModel({ api }, Dispatchers.Default).also { created += it }
    }

    private fun ScheduleViewModel.await(pred: (ScheduleUi) -> Boolean): ScheduleUi =
        runBlocking { withTimeout(5000) { ui.first(pred) } }

    private fun ScheduleViewModel.loaded() = await { it.loaded }

    private fun puts() = requests.filter { it.method == "PUT" }

    @Test fun load_fills_the_screen_from_the_display() {
        val ui = vm().loaded()
        assertFalse(ui.enabled)
        assertEquals("22:00", ui.everyday.off)
        assertEquals("08:00", ui.weekend?.on)
        assertFalse(ui.busy)
    }

    @Test fun load_failure_shows_error_and_retry_recovers() {
        settingsStatus = 500
        val v = vm()
        val failed = v.await { !it.busy }
        assertEquals(ScheduleMessages.LOAD_FAILED, failed.error)
        assertFalse(failed.loaded)

        settingsStatus = 200
        v.load()
        assertTrue(v.loaded().error == null)
    }

    @Test fun invalidPairBlocksSave() {
        val v = vm()
        v.loaded()
        v.setEveryday(LocalTime.of(7, 0), LocalTime.of(13, 0))
        v.save()
        assertEquals("The off time must come before the on time, overnight.", v.ui.value.error)
        assertTrue(puts().isEmpty())
    }

    @Test fun invalid_weekend_pair_blocks_save() {
        val v = vm()
        v.loaded()
        v.setWeekend(LocalTime.of(7, 0) to LocalTime.of(13, 0))
        v.save()
        assertEquals(ScheduleMessages.INVALID_PAIR, v.ui.value.error)
        assertTrue(puts().isEmpty())
    }

    @Test fun saveSendsPhoneTimeZone() {
        TimeZone.setDefault(TimeZone.getTimeZone("Australia/Sydney"))
        val v = vm()
        v.loaded()
        v.save()
        v.await { it.saved }
        val sent = ApiJson.decodeFromString<Settings>(puts().single().body.readUtf8())
        assertEquals("STD-10DST-11,M10.1.0,M4.1.0/3", sent.tz)
    }

    @Test fun weekendOffSendsNull() {
        val v = vm()
        v.loaded()
        v.setWeekend(null)
        v.save()
        v.await { it.saved }
        assertTrue(puts().single().body.readUtf8().contains("\"weekend\":null"))
    }

    @Test fun save_sends_the_edited_schedule() {
        val v = vm()
        v.loaded()
        v.setEnabled(true)
        v.setEveryday(LocalTime.of(23, 15), LocalTime.of(6, 5))
        v.save()
        v.await { it.saved }
        val s = ApiJson.decodeFromString<Settings>(puts().single().body.readUtf8()).schedule
        assertTrue(s.enabled)
        assertEquals("23:15", s.everyday.off)
        assertEquals("06:05", s.everyday.on)
        assertEquals("23:30", s.weekend?.off)
    }

    @Test fun save_keeps_the_brightness_read_just_before_the_put() {
        val v = vm()
        v.loaded() // brightness 33 at load time
        brightness = 77 // changed on Home meanwhile
        v.save()
        v.await { it.saved }
        assertEquals(77, ApiJson.decodeFromString<Settings>(puts().single().body.readUtf8()).brightness)
    }

    @Test fun saveKeepsClock() {
        clockMember = ""","clock":{"enabled":true,"brightness":8,"face":"tape","hour24":false}"""
        val v = vm()
        v.loaded()
        v.save()
        v.await { it.saved }
        val sent = ApiJson.decodeFromString<Settings>(puts().single().body.readUtf8())
        assertEquals(ClockSettings(true, 8, "tape", false), sent.clock)
    }

    @Test fun put_failure_shows_error_and_is_not_saved() {
        putStatus = 500
        val v = vm()
        v.loaded()
        v.save()
        val ui = v.await { !it.busy && it.error != null }
        assertEquals(ScheduleMessages.SAVE_FAILED, ui.error)
        assertFalse(ui.saved)
    }

    @Test fun editing_clears_a_previous_error() {
        val v = vm()
        v.loaded()
        v.setEveryday(LocalTime.of(7, 0), LocalTime.of(13, 0))
        v.save()
        assertNotNull(v.ui.value.error)
        v.setEveryday(LocalTime.of(22, 0), LocalTime.of(7, 0))
        assertNull(v.ui.value.error)
    }
}
