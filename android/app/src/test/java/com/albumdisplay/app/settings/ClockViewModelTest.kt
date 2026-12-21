package com.albumdisplay.app.settings

import com.albumdisplay.app.api.DisplayApi
import kotlinx.coroutines.asCoroutineDispatcher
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
import java.util.concurrent.CopyOnWriteArrayList
import java.util.concurrent.CountDownLatch
import java.util.concurrent.Executors
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicInteger

class ClockViewModelTest {
    private lateinit var server: MockWebServer
    private val executor = Executors.newSingleThreadExecutor()
    private val dispatcher = executor.asCoroutineDispatcher()
    private val requests = CopyOnWriteArrayList<RecordedRequest>()
    private val created = mutableListOf<ClockViewModel>()

    /** The display's stored settings; a PUT that succeeds replaces them. */
    @Volatile private var clockJson: String? = """{"enabled":false,"brightness":8,"face":"flip","hour24":false}"""
    @Volatile private var putStatus = 204
    @Volatile private var previewStatus = 204
    @Volatile private var firstPutGate: CountDownLatch? = null
    private val putsSeen = AtomicInteger(0)
    private val putsInFlight = AtomicInteger(0)
    @Volatile private var maxPutsInFlight = 0

    private fun settingsBody() =
        """{"brightness":50,"tz":"AEST-10AEDT,M10.1.0,M4.1.0/3","schedule":{"enabled":true,"everyday":{"off":"23:00","on":"07:00"},"weekend":null}""" +
            (clockJson?.let { ""","clock":$it""" } ?: "") + "}"

    @Before fun setUp() {
        server = MockWebServer()
        server.dispatcher = object : Dispatcher() {
            override fun dispatch(request: RecordedRequest): MockResponse {
                requests += request
                return when ("${request.method} ${request.path}") {
                    "GET /settings" -> MockResponse().setBody(settingsBody())
                    "PUT /settings" -> {
                        val n = putsSeen.incrementAndGet()
                        val now = putsInFlight.incrementAndGet()
                        maxPutsInFlight = maxOf(maxPutsInFlight, now)
                        try {
                            if (n == 1) firstPutGate?.await(5, TimeUnit.SECONDS)
                            if (putStatus == 204) {
                                val body = request.body.clone().readUtf8()
                                clockJson = Regex(""""clock":(\{[^}]*\})""").find(body)?.groupValues?.get(1) ?: clockJson
                            }
                            MockResponse().setResponseCode(putStatus)
                        } finally { putsInFlight.decrementAndGet() }
                    }
                    "POST /clock/preview" -> MockResponse().setResponseCode(previewStatus)
                    else -> MockResponse().setResponseCode(404)
                }
            }
        }
        server.start()
    }

    @After fun tearDown() {
        created.forEach { runCatching { ClockViewModel::class.java.getDeclaredMethod("onCleared").apply { isAccessible = true }.invoke(it) } }
        runCatching { server.shutdown() }
        executor.shutdownNow()
    }

    private fun vm(): ClockViewModel {
        val api = DisplayApi(DisplayApi.baseUrl("${server.hostName}:${server.port}"), "k", OkHttpClient())
        return ClockViewModel({ api }, dispatcher, throttleMs = 0).also { created += it }
    }

    /** Runs [block] on the view model's own thread: the class is not thread-safe by design. */
    private fun <T> onVm(block: () -> T): T = runBlocking(dispatcher) { block() }

    private fun ClockViewModel.await(pred: (ClockUi?) -> Boolean): ClockUi? =
        runBlocking { withTimeout(5000) { ui.first(pred) } }

    private fun ClockViewModel.refreshed(): ClockViewModel {
        runBlocking { withTimeout(5000) { refresh().join() } }
        return this
    }

    private fun calls() = requests.map { "${it.method} ${it.path}" }
    private fun puts() = requests.filter { it.method == "PUT" }

    @Test fun refreshReadsClock() {
        val v = vm().refreshed()
        assertEquals(ClockUi(enabled = false, face = "flip", brightness = 8, hour24 = false), v.ui.value)
    }

    @Test fun refreshWithoutClockIsNull() {
        clockJson = null
        val v = vm().refreshed()
        assertNull(v.ui.value)
        runBlocking { v.setFace("sunset").join() }
        v.onBrightnessDrag(40)
        v.onBrightnessRelease()
        assertNull(v.ui.value)
        assertEquals(listOf("GET /settings"), calls())
    }

    @Test fun setFaceSavesAndPreviews() {
        val v = vm().refreshed()
        requests.clear()
        runBlocking { v.setFace("sunset").join() }
        assertEquals(listOf("GET /settings", "PUT /settings", "POST /clock/preview"), calls())
        val body = puts().single().body.readUtf8()
        assertTrue(body, body.contains(""""face":"sunset""""))
        assertTrue(body, body.contains(""""brightness":8"""))
        assertTrue(body, body.contains(""""brightness":50"""))
        assertTrue(body, body.contains("AEST-10AEDT,M10.1.0,M4.1.0/3"))
        assertTrue(body, body.contains(""""off":"23:00""""))
        assertEquals("sunset", v.ui.value?.face)
        assertNull(v.ui.value?.error)
    }

    @Test fun setEnabledFailurePutsItBack() {
        val v = vm().refreshed()
        requests.clear()
        putStatus = 500
        runBlocking { v.setEnabled(true).join() }
        assertFalse(v.ui.value!!.enabled)
        assertEquals(SettingsMessages.UNREACHABLE, v.ui.value!!.error)
        assertFalse(calls().contains("POST /clock/preview"))
        // the next success clears the message
        putStatus = 204
        runBlocking { v.setEnabled(true).join() }
        assertTrue(v.ui.value!!.enabled)
        assertNull(v.ui.value!!.error)
    }

    @Test fun previewFailureIsSilent() {
        val v = vm().refreshed()
        previewStatus = 409
        runBlocking { v.setHour24(true).join() }
        assertTrue(calls().contains("POST /clock/preview"))
        assertNull(v.ui.value!!.error)
        assertTrue(v.ui.value!!.hour24)
    }

    @Test fun switchDuringSliderSaveKeepsBothChanges() {
        val v = vm().refreshed()
        requests.clear()
        val gate = CountDownLatch(1)
        firstPutGate = gate
        onVm { v.onBrightnessDrag(70); v.onBrightnessRelease() }
        // wait until the slider's save is in flight, then tap the switch
        val deadline = System.currentTimeMillis() + 5000
        while (putsInFlight.get() == 0 && System.currentTimeMillis() < deadline) Thread.sleep(5)
        val job = onVm { v.setHour24(true) }
        // give a (wrongly) unserialised second save the chance to reach the display while the first is held
        val overlap = System.currentTimeMillis() + 500
        while (putsInFlight.get() < 2 && System.currentTimeMillis() < overlap) Thread.sleep(5)
        gate.countDown()
        runBlocking { withTimeout(5000) { job.join() } }
        v.await { it != null && it.hour24 && it.brightness == 70 }
        assertEquals(1, maxPutsInFlight)
        val last = puts().last().body.readUtf8()
        assertTrue(last, last.contains(""""brightness":70"""))
        assertTrue(last, last.contains(""""hour24":true"""))
    }

    @Test fun dragSendsNewestOnly() {
        val v = vm().refreshed()
        requests.clear()
        val gate = CountDownLatch(1)
        firstPutGate = gate
        onVm { v.onBrightnessDrag(10) }
        val deadline = System.currentTimeMillis() + 5000
        while (putsInFlight.get() == 0 && System.currentTimeMillis() < deadline) Thread.sleep(5)
        onVm { v.onBrightnessDrag(20); v.onBrightnessDrag(30); v.onBrightnessDrag(40); v.onBrightnessRelease() }
        gate.countDown()
        val end = System.currentTimeMillis() + 5000
        while ((puts().size < 2 || clockJson?.contains(""""brightness":40""") != true) && System.currentTimeMillis() < end) Thread.sleep(5)
        Thread.sleep(200) // nothing further may follow
        assertEquals(2, puts().size)
        assertEquals(1, maxPutsInFlight)
        assertTrue(puts().last().body.readUtf8().contains(""""brightness":40"""))
        assertEquals(40, v.ui.value!!.brightness)
    }

    @Test fun dragFailurePutsSliderBack() {
        val v = vm().refreshed()
        putStatus = 500
        onVm { v.onBrightnessDrag(60); v.onBrightnessRelease() }
        val ui = v.await { it?.error != null }
        assertEquals(8, ui!!.brightness)
        assertEquals(SettingsMessages.UNREACHABLE, ui.error)
        assertNotNull(v.ui.value)
    }
}
