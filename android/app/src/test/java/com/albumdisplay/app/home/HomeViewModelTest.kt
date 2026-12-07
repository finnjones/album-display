package com.albumdisplay.app.home

import com.albumdisplay.app.api.ApiJson
import com.albumdisplay.app.api.ApiResult
import com.albumdisplay.app.api.Cover
import com.albumdisplay.app.api.DisplayApi
import com.albumdisplay.app.api.DisplayState
import com.albumdisplay.app.api.PowerState
import com.albumdisplay.app.api.Schedule
import com.albumdisplay.app.api.SchedulePair
import com.albumdisplay.app.api.Settings
import kotlinx.coroutines.delay
import kotlinx.coroutines.test.StandardTestDispatcher
import kotlinx.coroutines.test.TestScope
import kotlinx.coroutines.test.advanceTimeBy
import kotlinx.coroutines.test.advanceUntilIdle
import kotlinx.coroutines.test.runTest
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
import org.junit.Test

private fun power(reason: String = "schedule", on: Boolean = true) =
    PowerState(on, reason, 0, "22:00")

private fun st(
    coverId: String? = "c1",
    brightness: Int = 50,
    spotify: String = "linked",
    reason: String = "schedule",
    lastError: String = "",
) = DisplayState(
    power(reason), brightness, coverId?.let { Cover(it, "Title $it") }, spotify, true, lastError,
)

private val SETTINGS = Settings(
    50, "AEST-10AEDT,M10.1.0,M4.1.0/3",
    Schedule(true, SchedulePair("22:00", "07:00"), null),
)

private class FakeApi : HomeApi {
    var stateResult: ApiResult<DisplayState> = ApiResult.Ok(st())
    var coverCalls = 0
    val powerCalls = mutableListOf<String>()
    val puts = mutableListOf<Int>()
    var settings = SETTINGS
    var putDelayMs = 0L
    var inFlight = 0
    var maxInFlight = 0

    override suspend fun state() = stateResult
    override suspend fun getSettings(): ApiResult<Settings> = ApiResult.Ok(settings)
    override suspend fun putSettings(s: Settings): ApiResult<Unit> {
        inFlight++; maxInFlight = maxOf(maxInFlight, inFlight)
        try {
            delay(putDelayMs)
            puts += s.brightness
            settings = s
        } finally { inFlight-- }
        return ApiResult.Ok(Unit)
    }
    override suspend fun power(mode: String): ApiResult<Unit> { powerCalls += mode; return ApiResult.Ok(Unit) }
    override suspend fun cover(): ApiResult<IntArray?> { coverCalls++; return ApiResult.Ok(IntArray(4096) { 0xFF00FF00.toInt() }) }
}

class HomeViewModelTest {
    private var server: MockWebServer? = null

    @After fun tearDown() { server?.shutdown() }

    private fun TestScope.vm(api: HomeApi?) = HomeViewModel(
        apiProvider = { api },
        dispatcher = StandardTestDispatcher(testScheduler),
        clock = { testScheduler.currentTime },
    )

    @Test fun updateAvailableIsReadOnceOnStartAndShown() = runTest {
        var reads = 0
        val vm = HomeViewModel(
            apiProvider = { FakeApi() },
            dispatcher = StandardTestDispatcher(testScheduler),
            clock = { testScheduler.currentTime },
            updateAvailable = { reads++; true },
        )
        assertFalse(vm.ui.value.updateAvailable)
        vm.start()
        vm.start()
        advanceTimeBy(12_000)
        assertEquals(1, reads)
        assertTrue(vm.ui.value.updateAvailable)
        vm.stop()
    }

    @Test fun slowOrFailingUpdateLookupNeverBlocksHome() = runTest {
        val slow = HomeViewModel(
            apiProvider = { FakeApi() },
            dispatcher = StandardTestDispatcher(testScheduler),
            clock = { testScheduler.currentTime },
            updateAvailable = { delay(60_000); true },
        )
        slow.start()
        advanceTimeBy(1_000)
        assertFalse(slow.ui.value.loading)
        assertFalse(slow.ui.value.updateAvailable)
        slow.stop()

        val failing = HomeViewModel(
            apiProvider = { FakeApi() },
            dispatcher = StandardTestDispatcher(testScheduler),
            clock = { testScheduler.currentTime },
            updateAvailable = { error("boom") },
        )
        failing.start()
        advanceTimeBy(1_000)
        assertFalse(failing.ui.value.loading)
        assertFalse(failing.ui.value.updateAvailable)
        failing.stop()
    }

    @Test fun needsRelinkBanner() = runTest {
        val api = FakeApi().apply { stateResult = ApiResult.Ok(st(spotify = "needs_relink")) }
        val vm = vm(api)
        vm.refreshNow()
        assertTrue(vm.ui.value.needsRelink)
        api.stateResult = ApiResult.Ok(st(spotify = "not_linked"))
        vm.refreshNow()
        assertTrue(vm.ui.value.needsRelink)
        api.stateResult = ApiResult.Ok(st(spotify = "linked"))
        vm.refreshNow()
        assertFalse(vm.ui.value.needsRelink)
    }

    @Test fun overrideActiveAndUseSchedule() = runTest {
        val api = FakeApi().apply { stateResult = ApiResult.Ok(st(reason = "manual_on")) }
        val vm = vm(api)
        vm.refreshNow()
        assertTrue(vm.ui.value.overrideActive)
        vm.useSchedule()
        advanceUntilIdle()
        assertEquals(listOf("auto"), api.powerCalls)
        vm.setOn(false)
        advanceUntilIdle()
        assertEquals(listOf("auto", "off"), api.powerCalls)
    }

    @Test fun unreachableKeepsLastStatus() = runTest {
        val api = FakeApi()
        val vm = vm(api)
        vm.refreshNow()
        val before = vm.ui.value
        assertFalse(before.unreachable)
        assertFalse(before.loading)
        api.stateResult = ApiResult.Unreachable
        vm.refreshNow()
        assertTrue(vm.ui.value.unreachable)
        assertEquals(before.status, vm.ui.value.status)
        assertEquals(before.coverTitle, vm.ui.value.coverTitle)
        api.stateResult = ApiResult.Ok(st())
        vm.refreshNow()
        assertFalse(vm.ui.value.unreachable)
    }

    @Test fun noDisplaySavedShowsUnreachable() = runTest {
        val vm = vm(null)
        vm.refreshNow()
        assertTrue(vm.ui.value.unreachable)
        assertFalse(vm.ui.value.loading)
    }

    @Test fun unreachableWithRealApiAndDeadServer() = runTest {
        val s = MockWebServer().also { it.start() }
        val url = s.url("/")
        s.shutdown()
        val real = DisplayApi(url, "key", OkHttpClient()).asHomeApi()
        val vm = vm(real)
        vm.refreshNow()
        assertTrue(vm.ui.value.unreachable)
        assertFalse(vm.ui.value.loading)
    }

    @Test fun coverFetchedOnlyOnChange_realApi() = runTest {
        var coverRequests = 0
        var id = "a"
        val s = MockWebServer().also { server = it }
        s.dispatcher = object : Dispatcher() {
            override fun dispatch(request: RecordedRequest): MockResponse = when (request.path) {
                "/state" -> MockResponse().setBody(
                    ApiJson.encodeToString(DisplayState.serializer(), st(coverId = id)),
                )
                "/cover.raw" -> { coverRequests++; MockResponse().setBody(okio.Buffer().write(ByteArray(8192) { 0xFF.toByte() })) }
                else -> MockResponse().setResponseCode(404)
            }
        }
        s.start()
        val vm = vm(DisplayApi(s.url("/"), "key", OkHttpClient()).asHomeApi())
        vm.refreshNow()
        vm.refreshNow()
        assertEquals(1, coverRequests)
        assertEquals(0xFFFFFFFF.toInt(), vm.ui.value.coverPixels!![0])
        id = "b"
        vm.refreshNow()
        assertEquals(2, coverRequests)
    }

    @Test fun coverFetchedOnlyOnChange_fake() = runTest {
        val api = FakeApi()
        val vm = vm(api)
        vm.refreshNow(); vm.refreshNow()
        assertEquals(1, api.coverCalls)
        api.stateResult = ApiResult.Ok(st(coverId = "c2"))
        vm.refreshNow()
        assertEquals(2, api.coverCalls)
        api.stateResult = ApiResult.Ok(st(coverId = null))
        vm.refreshNow()
        assertNull(vm.ui.value.coverPixels)
        assertNull(vm.ui.value.coverTitle)
    }

    @Test fun pollsEveryFiveSecondsOnlyWhileStarted() = runTest {
        var states = 0
        val api = object : HomeApi by FakeApi() {
            override suspend fun state(): ApiResult<DisplayState> { states++; return ApiResult.Ok(st()) }
        }
        val vm = vm(api)
        vm.start()
        vm.start() // idempotent
        advanceTimeBy(1)
        assertEquals(1, states)
        advanceTimeBy(5000)
        assertEquals(2, states)
        advanceTimeBy(5000)
        assertEquals(3, states)
        vm.stop()
        advanceTimeBy(30_000)
        assertEquals(3, states)
    }

    @Test fun brightness_last_value_wins() = runTest {
        val api = FakeApi().apply { putDelayMs = 50 }
        val vm = vm(api)
        vm.refreshNow()
        for (v in listOf(10, 20, 30, 40)) {
            vm.onBrightnessDrag(v)
            advanceTimeBy(25)
        }
        vm.onBrightnessRelease()
        advanceUntilIdle()
        assertEquals(40, api.puts.last())
        assertTrue("puts=${api.puts}", api.puts.size <= 2)
        assertEquals(1, api.maxInFlight)
        assertEquals(40, vm.ui.value.brightness)
    }

    @Test fun brightness_throttles_long_drag_and_never_overlaps() = runTest {
        val api = FakeApi().apply { putDelayMs = 400 } // slower than the throttle
        val vm = vm(api)
        vm.refreshNow()
        var v = 0
        repeat(40) { v += 2; vm.onBrightnessDrag(v); advanceTimeBy(50) } // 2 s drag
        vm.onBrightnessRelease()
        advanceUntilIdle()
        assertEquals(80, api.puts.last())
        assertEquals(1, api.maxInFlight)
        assertTrue("puts=${api.puts}", api.puts.size <= 6)
    }

    @Test fun brightness_put_is_read_modify_write() = runTest {
        val api = FakeApi()
        val vm = vm(api)
        vm.onBrightnessDrag(30)
        advanceUntilIdle()
        // a schedule edit made elsewhere between two sends is preserved by the next one
        api.settings = api.settings.copy(schedule = Schedule(false, SchedulePair("23:00", "08:00"), null))
        vm.onBrightnessDrag(60)
        vm.onBrightnessRelease()
        advanceUntilIdle()
        assertEquals(60, api.settings.brightness)
        assertEquals("23:00", api.settings.schedule.everyday.off)
        assertFalse(api.settings.schedule.enabled)
    }

    @Test fun polls_do_not_move_slider_while_dragging_or_sending() = runTest {
        val api = FakeApi().apply { putDelayMs = 300 }
        val vm = vm(api)
        vm.refreshNow()
        vm.onBrightnessDrag(80)
        api.stateResult = ApiResult.Ok(st(brightness = 20))
        vm.refreshNow()
        assertEquals(80, vm.ui.value.brightness) // dragging
        vm.onBrightnessRelease()
        advanceTimeBy(100) // PUT in flight
        vm.refreshNow()
        assertEquals(80, vm.ui.value.brightness)
        advanceUntilIdle()
        api.stateResult = ApiResult.Ok(st(brightness = 80))
        vm.refreshNow()
        assertEquals(80, vm.ui.value.brightness)
        api.stateResult = ApiResult.Ok(st(brightness = 35)) // idle: display value is adopted
        vm.refreshNow()
        assertEquals(35, vm.ui.value.brightness)
    }

    @Test fun homeUiEqualityUsesPixelContent() {
        val a = HomeUi(coverPixels = intArrayOf(1, 2))
        val b = HomeUi(coverPixels = intArrayOf(1, 2))
        assertEquals(a, b)
        assertEquals(a.hashCode(), b.hashCode())
        assertFalse(a == HomeUi(coverPixels = intArrayOf(1, 3)))
        assertNotNull(a.coverPixels)
    }
}
