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
import com.albumdisplay.app.api.SpotifyLimit
import com.albumdisplay.app.api.WifiState
import com.albumdisplay.app.data.SeenSignal
import com.albumdisplay.app.domain.SignalMessages
import kotlinx.coroutines.delay
import kotlinx.coroutines.test.StandardTestDispatcher
import kotlinx.coroutines.test.TestScope
import kotlinx.coroutines.test.advanceTimeBy
import kotlinx.coroutines.test.advanceUntilIdle
import kotlinx.coroutines.test.runCurrent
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
    quality: String? = null,
) = DisplayState(
    power(reason), brightness, coverId?.let { Cover(it, "Title $it") }, spotify, true, lastError,
    wifi = quality?.let { WifiState(quality = it) },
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

    /** Answers given before [stateResult], one per read. */
    val nextStates = ArrayDeque<ApiResult<DisplayState>>()
    var stateReads = 0
    override suspend fun state(): ApiResult<DisplayState> { stateReads++; return nextStates.removeFirstOrNull() ?: stateResult }
    override suspend fun getSettings(): ApiResult<Settings> { delay(getDelayMs); return ApiResult.Ok(settings) }
    override suspend fun putSettings(s: Settings): ApiResult<Unit> {
        inFlight++; maxInFlight = maxOf(maxInFlight, inFlight)
        try {
            delay(putDelayMs)
            puts += s.brightness
            settings = s
        } finally { inFlight-- }
        return ApiResult.Ok(Unit)
    }
    var powerResult: ApiResult<Unit> = ApiResult.Ok(Unit)
    var powerDelayMs = 0L
    var powersDone = 0
    var getDelayMs = 0L
    override suspend fun power(mode: String): ApiResult<Unit> {
        powerCalls += mode
        delay(powerDelayMs)
        powersDone++
        return powerResult
    }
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
        assertTrue(vm.ui.value.reconnecting) // a single failed read is no longer an error
        assertFalse(vm.ui.value.unreachable)
        assertEquals(before.status, vm.ui.value.status)
        assertEquals(before.coverTitle, vm.ui.value.coverTitle)
        api.stateResult = ApiResult.Ok(st())
        vm.refreshNow()
        assertFalse(vm.ui.value.reconnecting)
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
        // one failed read is only "reconnecting"; the error waits for the patience clock
        assertTrue(vm.ui.value.reconnecting)
        assertFalse(vm.ui.value.unreachable)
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

    private fun TestScope.patientVm(
        api: HomeApi?,
        loadSignal: suspend () -> SeenSignal? = { null },
        saves: MutableList<SeenSignal> = mutableListOf(),
        provider: (suspend () -> HomeApi?)? = null,
    ) = HomeViewModel(
        apiProvider = provider ?: { api },
        dispatcher = StandardTestDispatcher(testScheduler),
        clock = { testScheduler.currentTime },
        loadSignal = loadSignal,
        saveSignal = { saves += it },
    )

    @Test fun failedReadShowsReconnectingNotError() = runTest {
        val api = FakeApi()
        val vm = patientVm(api)
        vm.start()
        advanceTimeBy(1)
        val before = vm.ui.value
        api.stateResult = ApiResult.Unreachable
        advanceTimeBy(5_000)
        val ui = vm.ui.value
        assertTrue(ui.reconnecting)
        assertFalse(ui.unreachable)
        assertEquals(before.status, ui.status)
        assertEquals(before.coverTitle, ui.coverTitle)
        assertNotNull(ui.coverPixels)
        assertFalse(ui.loading)
        vm.stop()
    }

    @Test fun errorOnlyAfter20sWithoutARead() = runTest {
        val api = FakeApi()
        val vm = patientVm(api)
        vm.start()
        advanceTimeBy(1) // last Ok at T = 0
        api.stateResult = ApiResult.Unreachable
        advanceTimeBy(19_998) // now T + 19_999
        assertFalse(vm.ui.value.unreachable)
        assertTrue(vm.ui.value.reconnecting)
        advanceTimeBy(1) // T + 20_000
        runCurrent()
        assertTrue(vm.ui.value.unreachable)
        assertFalse(vm.ui.value.reconnecting)
        vm.stop()
    }

    @Test fun firstLoadSpinsUpTo20s() = runTest {
        val api = FakeApi().apply { stateResult = ApiResult.Unreachable }
        val vm = patientVm(api)
        vm.start()
        advanceTimeBy(19_999)
        assertTrue(vm.ui.value.loading)
        assertFalse(vm.ui.value.unreachable)
        advanceTimeBy(1)
        runCurrent()
        assertFalse(vm.ui.value.loading)
        assertTrue(vm.ui.value.unreachable)
        vm.stop()
    }

    @Test fun slowLookupStillErrorsAt20s() = runTest {
        val vm = patientVm(null, provider = { delay(60_000); null })
        vm.start()
        advanceTimeBy(19_999)
        assertFalse(vm.ui.value.unreachable)
        advanceTimeBy(1)
        runCurrent()
        assertTrue(vm.ui.value.unreachable)
        assertFalse(vm.ui.value.loading)
        vm.stop()
    }

    @Test fun recoversByItself() = runTest {
        val api = FakeApi().apply { stateResult = ApiResult.Unreachable }
        val vm = patientVm(api)
        vm.start()
        advanceTimeBy(21_000)
        assertTrue(vm.ui.value.unreachable)
        api.stateResult = ApiResult.Ok(st())
        advanceTimeBy(5_000)
        assertFalse(vm.ui.value.unreachable)
        assertFalse(vm.ui.value.reconnecting)
        assertFalse(vm.ui.value.loading)
        vm.stop()
    }

    @Test fun stopCancelsPatience() = runTest {
        val api = FakeApi().apply { stateResult = ApiResult.Unreachable }
        val vm = patientVm(api)
        vm.start()
        advanceTimeBy(10_000)
        vm.stop()
        advanceTimeBy(60_000)
        assertFalse(vm.ui.value.unreachable)
    }

    @Test fun signalShownAndRemembered() = runTest {
        val api = FakeApi().apply { stateResult = ApiResult.Ok(st(quality = "weak")) }
        val saves = mutableListOf<SeenSignal>()
        val vm = patientVm(api, saves = saves)
        vm.start()
        advanceTimeBy(1)
        assertEquals("weak", vm.ui.value.signal)
        assertEquals(listOf(SeenSignal("weak", 0)), saves)
        advanceTimeBy(5_000) // next poll, same band, soon
        assertEquals(1, saves.size)
        advanceTimeBy(595_000) // 600_000 ms after the save
        assertEquals(2, saves.size)
        assertEquals(SeenSignal("weak", 600_000), saves[1])
        api.stateResult = ApiResult.Ok(st(quality = "good"))
        advanceTimeBy(5_000)
        assertEquals(3, saves.size)
        assertEquals("good", saves[2].band)
        vm.stop()
    }

    @Test fun failedSignalSaveNeverStopsPolling() = runTest {
        val api = FakeApi().apply { stateResult = ApiResult.Ok(st(quality = "weak")) }
        var attempts = 0
        val vm = HomeViewModel(
            apiProvider = { api },
            dispatcher = StandardTestDispatcher(testScheduler),
            clock = { testScheduler.currentTime },
            saveSignal = { attempts++; throw java.io.IOException("disk full") },
        )
        vm.start()
        advanceTimeBy(1)
        runCurrent()
        assertEquals("weak", vm.ui.value.signal)
        assertFalse(vm.ui.value.unreachable)
        assertFalse(vm.ui.value.reconnecting)
        assertEquals(1, attempts)
        api.stateResult = ApiResult.Ok(st(quality = "good", coverId = "c2"))
        advanceTimeBy(5_000) // the next poll still runs and is picked up
        runCurrent()
        assertEquals("good", vm.ui.value.signal)
        assertEquals("Title c2", vm.ui.value.coverTitle)
        assertEquals(2, attempts) // retried because the band changed, not on every poll
        advanceTimeBy(5_000)
        runCurrent()
        assertEquals(2, attempts) // same band, within 600 s: not retried
        vm.stop()
    }

    @Test fun weakNoticeFollowsTheRule() = runTest {
        val api = FakeApi().apply { stateResult = ApiResult.Ok(st(quality = "weak", lastError = "spotify_unreachable")) }
        val vm = patientVm(api)
        vm.refreshNow()
        assertTrue(vm.ui.value.weakNotice)
        api.stateResult = ApiResult.Ok(st(quality = "weak", lastError = ""))
        vm.refreshNow()
        assertFalse(vm.ui.value.weakNotice)
    }

    @Test fun displayErrorTextFollowsTheState() = runTest {
        val api = FakeApi().apply { stateResult = ApiResult.Ok(st(lastError = "spotify_unreachable")) }
        val vm = patientVm(api)
        vm.refreshNow()
        assertEquals("Display error: spotify_unreachable", vm.ui.value.errorText)
        api.stateResult = ApiResult.Ok(
            st(lastError = "spotify_rate_limited").copy(
                spotifyLimit = SpotifyLimit(mode = "held", holdS = 3600, lastReason = "quota", lastRetryAfterS = 3600),
            ),
        )
        vm.refreshNow()
        assertTrue(vm.ui.value.errorText.startsWith("Spotify asked the display to wait (its daily limit)."))
        api.stateResult = ApiResult.Ok(st(lastError = ""))
        vm.refreshNow()
        assertEquals("", vm.ui.value.errorText)
    }

    @Test fun errorTextUsesRememberedSignal() = runTest {
        val api = FakeApi().apply { stateResult = ApiResult.Unreachable }
        val vm = patientVm(api, loadSignal = { SeenSignal("very_weak", testScheduler.currentTime - 3_600_000) })
        vm.start()
        advanceTimeBy(20_000)
        runCurrent()
        assertTrue(vm.ui.value.unreachable)
        assertEquals(SignalMessages.UNREACHABLE_WEAK, vm.ui.value.unreachableText)
        vm.stop()
    }

    @Test fun oldFirmwareHasNoSignal() = runTest {
        val saves = mutableListOf<SeenSignal>()
        val vm = patientVm(FakeApi(), saves = saves) // wifi == null
        vm.refreshNow()
        assertEquals("", vm.ui.value.signal)
        assertFalse(vm.ui.value.weakNotice)
        assertTrue(saves.isEmpty())
    }

    @Test fun failedPowerShowsErrorAtOnce() = runTest {
        val api = FakeApi().apply { powerResult = ApiResult.Unreachable }
        val vm = patientVm(api)
        vm.refreshNow()
        vm.setOn(false)
        advanceTimeBy(1)
        assertTrue(vm.ui.value.unreachable)
        assertFalse(vm.ui.value.reconnecting)
    }

    // ---- One 20 s deadline on each action the owner starts, the display look-up included ----

    @Test fun powerWhoseLookupHangsErrorsAtTheDeadlineAndIsNeverSent() = runTest {
        val api = FakeApi()
        val vm = patientVm(null, provider = { delay(60_000); api })
        vm.setOn(true)
        advanceTimeBy(19_999)
        assertFalse(vm.ui.value.unreachable)
        advanceTimeBy(1)
        runCurrent()
        assertTrue(vm.ui.value.unreachable)
        assertFalse(vm.ui.value.reconnecting)
        advanceTimeBy(120_000)
        runCurrent()
        assertTrue(api.powerCalls.isEmpty()) // the look-up was abandoned, so nothing is sent late
    }

    @Test fun powerWhoseRequestHangsIsAbandonedAtTheDeadline() = runTest {
        val api = FakeApi().apply { powerDelayMs = 60_000 }
        val vm = patientVm(api)
        vm.setOn(false)
        advanceTimeBy(19_999)
        assertFalse(vm.ui.value.unreachable)
        advanceTimeBy(1)
        runCurrent()
        assertTrue(vm.ui.value.unreachable)
        assertEquals(listOf("off"), api.powerCalls)
        advanceTimeBy(120_000)
        runCurrent()
        assertEquals(0, api.powersDone) // cancelled, not left running
        assertEquals(listOf("off"), api.powerCalls) // and never sent again
    }

    @Test fun brightnessIsBoundedAsAWhole() = runTest {
        // Each step alone is well inside 20 s; together (8 + 8 + 8 s) they are not.
        var lookupMs = 8_000L
        val api = FakeApi().apply { getDelayMs = 8_000; putDelayMs = 8_000 }
        val vm = patientVm(null, provider = { delay(lookupMs); api })
        vm.onBrightnessDrag(30)
        vm.onBrightnessRelease()
        advanceTimeBy(19_999)
        assertFalse(vm.ui.value.unreachable)
        advanceTimeBy(1)
        runCurrent()
        assertTrue(vm.ui.value.unreachable)
        advanceTimeBy(60_000)
        runCurrent()
        assertTrue(api.puts.isEmpty()) // the write was abandoned
        // The slider is not left locked: the display's own value is adopted again.
        lookupMs = 0
        api.stateResult = ApiResult.Ok(st(brightness = 35))
        vm.refreshNow()
        assertEquals(35, vm.ui.value.brightness)
        assertFalse(vm.ui.value.unreachable)
    }

    @Test fun anActionInsideTheDeadlineIsUnaffected() = runTest {
        val api = FakeApi().apply { powerDelayMs = 19_000 }
        val vm = patientVm(api)
        vm.refreshNow()
        vm.setOn(false)
        advanceTimeBy(25_000)
        runCurrent()
        assertEquals(1, api.powersDone)
        assertFalse(vm.ui.value.unreachable)
        assertFalse(vm.ui.value.reconnecting)
    }

    @Test fun aSlowBrightnessChangeInsideTheDeadlineIsSent() = runTest {
        val api = FakeApi().apply { getDelayMs = 9_000; putDelayMs = 9_000 }
        val vm = patientVm(api)
        vm.onBrightnessDrag(70)
        vm.onBrightnessRelease()
        advanceTimeBy(25_000)
        runCurrent()
        assertEquals(listOf(70), api.puts)
        assertFalse(vm.ui.value.unreachable)
    }

    @Test fun homeUiEqualityUsesPixelContent() {
        val a = HomeUi(coverPixels = intArrayOf(1, 2))
        val b = HomeUi(coverPixels = intArrayOf(1, 2))
        assertEquals(a, b)
        assertEquals(a.hashCode(), b.hashCode())
        assertFalse(a == HomeUi(coverPixels = intArrayOf(1, 3)))
        assertNotNull(a.coverPixels)
    }

    private fun powered(on: Boolean, reason: String = if (on) "manual_on" else "manual_off") =
        ApiResult.Ok(st().copy(power = power(reason, on)))

    @Test fun theButtonMovesAtOnceBeforeTheDisplayAnswers() = runTest {
        val api = FakeApi().apply { stateResult = powered(true); powerDelayMs = 3_000 }
        val vm = vm(api)
        vm.refreshNow()
        vm.setOn(false)
        assertFalse(vm.ui.value.on)
        assertEquals("Turning off…", vm.ui.value.status)
        api.stateResult = powered(false)
        advanceUntilIdle()
        assertFalse(vm.ui.value.on)
        assertEquals("Off until 22:00", vm.ui.value.status)
    }

    @Test fun anOldAnswerAfterTheTapDoesNotMoveTheButtonBack() = runTest {
        val api = FakeApi().apply { stateResult = powered(true) }
        val vm = vm(api)
        vm.refreshNow()
        api.nextStates += powered(true) // the display has not caught up yet
        api.stateResult = powered(false)
        vm.setOn(false)
        runCurrent()
        assertFalse(vm.ui.value.on)
        advanceTimeBy(300)
        assertFalse(vm.ui.value.on)
        assertEquals("Off until 22:00", vm.ui.value.status) // read again at once, not at the next 5 s poll
    }

    @Test fun aPollDuringTheRequestDoesNotMoveTheButtonBack() = runTest {
        val api = FakeApi().apply { stateResult = powered(true); powerDelayMs = 2_000 }
        val vm = vm(api)
        vm.refreshNow()
        vm.setOn(false)
        runCurrent()
        vm.refreshNow()
        assertFalse(vm.ui.value.on)
        assertEquals("Turning off…", vm.ui.value.status)
        api.stateResult = powered(false)
        advanceUntilIdle()
        assertFalse(vm.ui.value.on)
    }

    @Test fun aDisplayThatNeverAgreesIsShownAsItIs() = runTest {
        val api = FakeApi().apply { stateResult = powered(true) }
        val vm = vm(api)
        vm.refreshNow()
        vm.setOn(false)
        advanceUntilIdle()
        assertTrue(vm.ui.value.on)
        assertTrue(vm.ui.value.status.startsWith("On"))
    }

    @Test fun aFailedTapPutsTheButtonBack() = runTest {
        val api = FakeApi().apply { stateResult = powered(true); powerResult = ApiResult.Unreachable }
        val vm = vm(api)
        vm.refreshNow()
        val before = vm.ui.value.status
        vm.setOn(false)
        advanceUntilIdle()
        assertTrue(vm.ui.value.on)
        assertEquals(before, vm.ui.value.status)
        assertTrue(vm.ui.value.unreachable)
    }

    @Test fun quickTapsAreSentOneAtATimeAndTheLastOneWins() = runTest {
        val api = FakeApi().apply { stateResult = powered(true); powerDelayMs = 500 }
        val vm = vm(api)
        vm.refreshNow()
        vm.setOn(false)
        runCurrent()
        vm.setOn(true)
        vm.setOn(false)
        vm.setOn(true)
        assertTrue(vm.ui.value.on)
        assertEquals(listOf("off"), api.powerCalls) // the first is still on its way
        advanceUntilIdle()
        assertEquals(listOf("off", "on"), api.powerCalls)
        assertTrue(vm.ui.value.on)
    }

    @Test fun backToScheduleHidesItsButtonAtOnce() = runTest {
        val api = FakeApi().apply { stateResult = powered(true); powerDelayMs = 1_000 }
        val vm = vm(api)
        vm.refreshNow()
        assertTrue(vm.ui.value.overrideActive)
        vm.useSchedule()
        assertFalse(vm.ui.value.overrideActive)
        api.nextStates += powered(true)
        api.stateResult = powered(false, "schedule")
        advanceUntilIdle()
        assertFalse(vm.ui.value.overrideActive)
        assertFalse(vm.ui.value.on)
    }
}
