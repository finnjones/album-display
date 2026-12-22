package com.albumdisplay.app.api

import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.async
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.test.runTest
import okhttp3.OkHttpClient
import okhttp3.mockwebserver.MockResponse
import okhttp3.mockwebserver.MockWebServer
import okhttp3.mockwebserver.SocketPolicy
import okio.Buffer
import java.io.File
import java.util.concurrent.TimeUnit
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test

class DisplayApiTest {
    private lateinit var server: MockWebServer
    private val key = "ab".repeat(32)

    @Before fun setUp() { server = MockWebServer(); server.start() }
    @After fun tearDown() { runCatching { server.shutdown() } }

    private fun api(deviceKey: String? = key) =
        DisplayApi(DisplayApi.baseUrl("${server.hostName}:${server.port}"), deviceKey, OkHttpClient())

    private val stateJson = """{"power":{"on":false,"reason":"schedule","manualOnRemainingS":0,"nextChange":"07:00"},"brightness":60,"cover":{"id":"abc","title":"Kind of Blue"},"spotify":"linked","clockSynced":true,"lastError":""}"""
    private val settingsJson = """{"brightness":60,"tz":"AEST-10AEDT,M10.1.0,M4.1.0/3","schedule":{"enabled":true,"everyday":{"off":"22:30","on":"07:00"},"weekend":null}}"""

    @Test fun sendsKeyOnStateNotOnInfo() = runTest {
        server.enqueue(MockResponse().setBody("""{"name":"AlbumDisplay-3F2A","firmware":"0.1.0","api":1,"setUp":true}"""))
        server.enqueue(MockResponse().setBody(stateJson))
        val info = api().info()
        assertEquals(ApiResult.Ok(Info("AlbumDisplay-3F2A", "0.1.0", 1, true)), info)
        api().state()
        val r1 = server.takeRequest(); val r2 = server.takeRequest()
        assertEquals("/info", r1.path); assertNull(r1.getHeader("X-Device-Key"))
        assertEquals("/state", r2.path); assertEquals(key, r2.getHeader("X-Device-Key"))
    }

    @Test fun parsesStateExample() = runTest {
        server.enqueue(MockResponse().setBody(stateJson))
        val expected = DisplayState(PowerState(false, "schedule", 0, "07:00"), 60, Cover("abc", "Kind of Blue"), "linked", true, "")
        assertEquals(ApiResult.Ok(expected), api().state())
    }

    @Test fun parsesNullCoverAndNextChange() = runTest {
        server.enqueue(MockResponse().setBody("""{"power":{"on":true,"reason":"schedule_disabled","manualOnRemainingS":0,"nextChange":null},"brightness":10,"cover":null,"spotify":"not_linked","clockSynced":false,"lastError":"x"}"""))
        val r = api().state() as ApiResult.Ok
        assertNull(r.value.cover); assertNull(r.value.power.nextChange)
    }

    @Test fun getSettingsParses() = runTest {
        server.enqueue(MockResponse().setBody(settingsJson))
        val r = api().getSettings() as ApiResult.Ok
        assertEquals(Settings(60, "AEST-10AEDT,M10.1.0,M4.1.0/3", Schedule(true, SchedulePair("22:30", "07:00"), null)), r.value)
        assertEquals("GET", server.takeRequest().method)
    }

    @Test fun coverReturns8192BytesAsArgbOr404() = runTest {
        val raw = ByteArray(8192)
        // pixel 0: RGB565 0xF800 (red) little-endian = 00 F8; pixel 1: 0x07E0 green = E0 07; pixel 2: 0x001F blue = 1F 00
        raw[0] = 0x00; raw[1] = 0xF8.toByte(); raw[2] = 0xE0.toByte(); raw[3] = 0x07; raw[4] = 0x1F; raw[5] = 0x00
        server.enqueue(MockResponse().setBody(Buffer().write(raw)))
        val r = api().cover() as ApiResult.Ok
        val px = r.value!!
        assertEquals(4096, px.size)
        assertEquals(0xFFFF0000.toInt(), px[0]); assertEquals(0xFF00FF00.toInt(), px[1]); assertEquals(0xFF0000FF.toInt(), px[2])
        assertEquals(0xFF000000.toInt(), px[3])
        server.enqueue(MockResponse().setResponseCode(404).setBody("""{"error":"no_cover"}"""))
        assertEquals(ApiResult.Ok(null), api().cover())
    }

    @Test fun coverWrongSizeIsMalformed() = runTest {
        server.enqueue(MockResponse().setBody(Buffer().write(ByteArray(100))))
        assertEquals(ApiResult.Malformed, api().cover())
    }

    @Test fun putSettingsSendsFullShape() = runTest {
        server.enqueue(MockResponse().setResponseCode(204))
        val s = Settings(60, "STD-10DST-11,M10.1.0,M4.1.0/3", Schedule(true, SchedulePair("22:30", "07:00"), null))
        assertEquals(ApiResult.Ok(Unit), api().putSettings(s))
        val req = server.takeRequest()
        assertEquals("PUT", req.method); assertEquals("/settings", req.path)
        assertEquals(key, req.getHeader("X-Device-Key"))
        assertTrue(req.getHeader("Content-Type")!!.startsWith("application/json"))
        assertEquals("""{"brightness":60,"tz":"STD-10DST-11,M10.1.0,M4.1.0/3","schedule":{"enabled":true,"everyday":{"off":"22:30","on":"07:00"},"weekend":null},"clock":null}""", req.body.readUtf8())
    }

    @Test fun badRequestCarriesReason() = runTest {
        server.enqueue(MockResponse().setResponseCode(400).setBody("""{"error":"brightness"}"""))
        val s = Settings(500, "x", Schedule(true, SchedulePair("22:30", "07:00"), null))
        assertEquals(ApiResult.BadRequest("brightness"), api().putSettings(s))
    }

    @Test fun badRequestWithGarbageBodyStillBadRequest() = runTest {
        server.enqueue(MockResponse().setResponseCode(400).setBody("<html>"))
        assertTrue(api().power("on") is ApiResult.BadRequest)
    }

    @Test fun unauthorized() = runTest {
        server.enqueue(MockResponse().setResponseCode(401).setBody("""{"error":"unauthorized"}"""))
        assertEquals(ApiResult.Unauthorized, api().state())
    }

    @Test fun serverErrorCarriesCode() = runTest {
        server.enqueue(MockResponse().setResponseCode(500))
        assertEquals(ApiResult.UnexpectedStatus(500), api().state())
        server.enqueue(MockResponse().setResponseCode(503))
        assertEquals(ApiResult.UnexpectedStatus(503), api().power("off"))
    }

    @Test fun malformedJsonIsMalformed() = runTest {
        server.enqueue(MockResponse().setBody("{not json"))
        assertEquals(ApiResult.Malformed, api().state())
        server.enqueue(MockResponse().setBody("""{"name":"x"}"""))
        assertEquals(ApiResult.Malformed, api().info())
    }

    @Test fun wrongSuccessCodeIsUnexpected() = runTest {
        server.enqueue(MockResponse().setResponseCode(200))
        assertEquals(ApiResult.UnexpectedStatus(200), api().power("on"))
        server.enqueue(MockResponse().setResponseCode(204))
        assertEquals(ApiResult.UnexpectedStatus(204), api().reset())
    }

    @Test fun powerSendsMode() = runTest {
        server.enqueue(MockResponse().setResponseCode(204))
        assertEquals(ApiResult.Ok(Unit), api().power("auto"))
        val req = server.takeRequest()
        assertEquals("POST", req.method); assertEquals("/power", req.path)
        assertEquals("""{"mode":"auto"}""", req.body.readUtf8())
    }

    @Test fun linkAndUnlinkSpotify() = runTest {
        server.enqueue(MockResponse().setResponseCode(204))
        server.enqueue(MockResponse().setResponseCode(204))
        assertEquals(ApiResult.Ok(Unit), api().linkSpotify("cid", "rt"))
        assertEquals(ApiResult.Ok(Unit), api().unlinkSpotify())
        val a = server.takeRequest(); val b = server.takeRequest()
        assertEquals("POST", a.method); assertEquals("/spotify", a.path)
        assertEquals("""{"clientId":"cid","refreshToken":"rt"}""", a.body.readUtf8())
        assertEquals("DELETE", b.method); assertEquals("/spotify", b.path)
    }

    @Test fun resetExpects202() = runTest {
        server.enqueue(MockResponse().setResponseCode(202))
        assertEquals(ApiResult.Ok(Unit), api().reset())
        val req = server.takeRequest()
        assertEquals("POST", req.method); assertEquals("/reset", req.path)
    }

    @Test fun clockPreviewPosts() = runTest {
        server.enqueue(MockResponse().setResponseCode(204))
        assertEquals(ApiResult.Ok(Unit), api().clockPreview())
        val req = server.takeRequest()
        assertEquals("POST", req.method); assertEquals("/clock/preview", req.path)
        assertEquals(key, req.getHeader("X-Device-Key"))
        server.enqueue(MockResponse().setResponseCode(409).setBody("""{"error":"busy"}"""))
        val r = api().clockPreview()
        assertTrue(r !is ApiResult.Ok<*>)
    }

    @Test fun clockPreviewIsNeverResent() = runTest {
        server.enqueue(drop())
        assertEquals(ApiResult.Unreachable, api().clockPreview())
        assertEquals(1, server.requestCount)
    }

    @Test fun deadServerIsUnreachable() = runTest {
        val a = api()
        server.shutdown()
        assertEquals(ApiResult.Unreachable, a.state())
        assertEquals(ApiResult.Unreachable, a.info())
        assertEquals(ApiResult.Unreachable, a.cover())
    }

    @Test fun hostPortParsing() {
        assertEquals("http://albumdisplay.local/", DisplayApi.baseUrl("albumdisplay.local").toString())
        assertEquals("http://192.168.1.5/", DisplayApi.baseUrl("192.168.1.5").toString())
        assertEquals("http://127.0.0.1:8080/", DisplayApi.baseUrl("127.0.0.1:8080").toString())
    }

    // ---- POST /update ----

    private fun firmwareFile(size: Int = 100_000): File =
        File.createTempFile("firmware", ".bin").also { f -> f.deleteOnExit(); f.writeBytes(ByteArray(size) { (it * 7).toByte() }) }

    @Test fun updateFirmware_sendsHeadersLengthAndBody() = runTest {
        val f = firmwareFile()
        server.enqueue(MockResponse().setBody("""{"ok":true,"build":3}"""))
        val progress = mutableListOf<Float>()
        val r = api().updateFirmware(f, "SIG==") { progress += it }
        assertEquals(ApiResult.Ok(Unit), r)
        val req = server.takeRequest()
        assertEquals("POST", req.method)
        assertEquals("/update", req.path)
        assertEquals(key, req.getHeader("X-Device-Key"))
        assertEquals("SIG==", req.getHeader("X-Update-Signature"))
        assertEquals("application/octet-stream", req.getHeader("Content-Type"))
        assertEquals(f.length().toString(), req.getHeader("Content-Length"))
        assertNull(req.getHeader("Transfer-Encoding"))
        assertNull(req.getHeader("Expect"))
        assertTrue(f.readBytes().contentEquals(req.body.readByteArray()))
        assertEquals(1f, progress.last(), 0f)
        assertTrue(progress.all { it in 0f..1f })
        assertEquals(progress.sorted(), progress)
    }

    @Test fun updateFirmware_refusalsKeepTheirReason() = runTest {
        server.enqueue(MockResponse().setResponseCode(422).setBody("""{"error":"bad_signature"}"""))
        server.enqueue(MockResponse().setResponseCode(409).setBody("""{"error":"busy"}"""))
        server.enqueue(MockResponse().setResponseCode(400).setBody("""{"error":"size_mismatch"}"""))
        val f = firmwareFile(1000)
        assertEquals(ApiResult.Refused(422, "bad_signature"), api().updateFirmware(f, "s") {})
        assertEquals(ApiResult.Refused(409, "busy"), api().updateFirmware(f, "s") {})
        assertEquals(ApiResult.Refused(400, "size_mismatch"), api().updateFirmware(f, "s") {})
    }

    @Test fun updateFirmware_401IsUnauthorized() = runTest {
        server.enqueue(MockResponse().setResponseCode(401).setBody("""{"error":"unauthorized"}"""))
        assertEquals(ApiResult.Unauthorized, api().updateFirmware(firmwareFile(1000), "s") {})
    }

    @Test fun updateFirmware_errorWithoutJsonIsUnexpectedStatus() = runTest {
        server.enqueue(MockResponse().setResponseCode(500))
        assertEquals(ApiResult.UnexpectedStatus(500), api().updateFirmware(firmwareFile(1000), "s") {})
    }

    @Test fun updateFirmware_serverClosingMidUploadIsUnreachable() = runTest {
        server.enqueue(MockResponse().setSocketPolicy(SocketPolicy.DISCONNECT_DURING_REQUEST_BODY))
        assertEquals(ApiResult.Unreachable, api().updateFirmware(firmwareFile(2_000_000), "s") {})
        assertEquals(1, server.requestCount) // no silent second upload
    }

    @Test fun updateFirmware_slowResponseDoesNotTimeOut() = runTest {
        server.enqueue(MockResponse().setBody("""{"ok":true,"build":3}""").setHeadersDelay(12, java.util.concurrent.TimeUnit.SECONDS))
        assertEquals(ApiResult.Ok(Unit), api().updateFirmware(firmwareFile(1000), "s") {})
    }

    // OkHttp 4.12 (HTTP/1.1) throws from execute() when the body write fails, so a reply sent before the body
    // was fully read is not visible: the answer is Unreachable, without a retry. Pinned so a change is noticed.
    @Test fun updateFirmware_earlyRefusalOnLargeBodyIsUnreachableAndNotRetried() = runTest {
        server.enqueue(
            MockResponse().setResponseCode(409).setBody("""{"error":"busy"}""")
                .setSocketPolicy(SocketPolicy.DO_NOT_READ_REQUEST_BODY),
        )
        val r = api().updateFirmware(firmwareFile(20_000_000), "s") {}
        assertEquals(ApiResult.Unreachable, r)
        assertEquals(1, server.requestCount)
    }

    @Test fun updateFirmware_earlyUnauthorizedOnLargeBodyIsUnreachable() = runTest {
        server.enqueue(
            MockResponse().setResponseCode(401).setBody("""{"error":"unauthorized"}""")
                .setSocketPolicy(SocketPolicy.DO_NOT_READ_REQUEST_BODY),
        )
        assertEquals(ApiResult.Unreachable, api().updateFirmware(firmwareFile(20_000_000), "s") {})
    }

    @Test fun state_timesOutWhenTheServerStalls() = runTest {
        server.enqueue(MockResponse().setBody(stateJson).setHeadersDelay(11, java.util.concurrent.TimeUnit.SECONDS))
        assertEquals(ApiResult.Unreachable, api().state())
    }

    // ---- Wi-Fi history, limits, one re-send ----

    @Test fun wifiHistoryIsKeyedAndParsed() = runTest {
        server.enqueue(MockResponse().setBody("""{"minutes":120,"rssiMin":[-70,null],"ok":[true,null]}"""))
        assertEquals(ApiResult.Ok(WifiHistory(120, listOf(-70, null), listOf(true, null))), api().wifiHistory())
        val req = server.takeRequest()
        assertEquals("/wifi/history", req.path)
        assertEquals(key, req.getHeader("X-Device-Key"))
    }

    @Test fun wifiHistoryMissingIsNotOk() = runTest {
        server.enqueue(MockResponse().setResponseCode(404))
        assertEquals(ApiResult.UnexpectedStatus(404), api().wifiHistory())
    }

    @Test fun slowReplyWithinNewLimitIsOk() = runTest {
        server.enqueue(MockResponse().setBody(stateJson).setHeadersDelay(6, java.util.concurrent.TimeUnit.SECONDS))
        assertTrue(api().state() is ApiResult.Ok)
    }

    private fun drop() = MockResponse().setSocketPolicy(SocketPolicy.DISCONNECT_AFTER_REQUEST)
    private val someSettings = Settings(60, "UTC0", Schedule(true, SchedulePair("22:30", "07:00"), null))

    @Test fun powerIsSentOnceMoreWhenUnreachable() = runTest {
        server.enqueue(drop()); server.enqueue(MockResponse().setResponseCode(204))
        assertEquals(ApiResult.Ok(Unit), api().power("on"))
        assertEquals(2, server.requestCount)
    }

    @Test fun settingsAreSentOnceMore() = runTest {
        server.enqueue(drop()); server.enqueue(MockResponse().setResponseCode(204))
        assertEquals(ApiResult.Ok(Unit), api().putSettings(someSettings))
        assertEquals(2, server.requestCount)
    }

    // The display may have taken the first POST and already swapped the token; a re-sent older token could undo it.
    @Test fun spotifyLinkIsSentOnlyOnce() = runTest {
        server.enqueue(drop()); server.enqueue(MockResponse().setResponseCode(204))
        assertEquals(ApiResult.Unreachable, api().linkSpotify("cid", "rt"))
        assertEquals(1, server.requestCount)
    }

    // ---- cancellation and the reachability check ----

    @Test fun cancelledRequestEndsAtOnceAndIsNeverResent() = runBlocking {
        server.enqueue(MockResponse().setSocketPolicy(SocketPolicy.NO_RESPONSE))
        server.enqueue(MockResponse().setResponseCode(204))
        val a = api()
        val job = async(Dispatchers.Default) { a.power("on") }
        assertNotNull(server.takeRequest(5, TimeUnit.SECONDS)) // the first try is on the wire
        val t0 = System.nanoTime()
        job.cancel()
        val outcome = runCatching { job.await() }
        val ms = (System.nanoTime() - t0) / 1_000_000
        assertTrue("came back as ${outcome.getOrNull()}", outcome.exceptionOrNull() is CancellationException)
        assertTrue("took $ms ms", ms < 1000)
        assertNull(server.takeRequest(1, TimeUnit.SECONDS)) // no second try after the cancel
        assertEquals(1, server.requestCount)
    }

    @Test fun reachCheckGivesUpAfter5s() = runBlocking {
        server.enqueue(MockResponse().setBody("""{"name":"AlbumDisplay-3F2A","firmware":"0.1.0","api":1,"setUp":true}""").setHeadersDelay(7, TimeUnit.SECONDS))
        val t0 = System.nanoTime()
        assertEquals(ApiResult.Unreachable, api().reachCheck())
        val ms = (System.nanoTime() - t0) / 1_000_000
        assertTrue("took $ms ms", ms in 4_500..6_500)
        assertNull(server.takeRequest().getHeader("X-Device-Key"))
    }

    @Test fun reachCheckReadsInfo() = runTest {
        server.enqueue(MockResponse().setBody("""{"name":"AlbumDisplay-3F2A","firmware":"0.1.0","api":1,"setUp":true}"""))
        assertEquals(ApiResult.Ok(Info("AlbumDisplay-3F2A", "0.1.0", 1, true)), api().reachCheck())
        assertEquals("/info", server.takeRequest().path)
    }

    @Test fun secondFailureIsUnreachable() = runTest {
        server.enqueue(drop()); server.enqueue(drop())
        assertEquals(ApiResult.Unreachable, api().power("on"))
        assertEquals(2, server.requestCount)
    }

    @Test fun resetAndUnlinkAreNeverResent() = runTest {
        server.enqueue(drop())
        assertEquals(ApiResult.Unreachable, api().reset())
        assertEquals(1, server.requestCount)
        server.enqueue(drop())
        assertEquals(ApiResult.Unreachable, api().unlinkSpotify())
        assertEquals(2, server.requestCount)
    }

    @Test fun refusalIsNotResent() = runTest {
        server.enqueue(MockResponse().setResponseCode(401).setBody("""{"error":"unauthorized"}"""))
        assertEquals(ApiResult.Unauthorized, api().power("on"))
        assertEquals(1, server.requestCount)
    }

    private val message = PhoneMessage("playing", "Kind of Blue", "Miles Davis", "So What")

    @Test fun nowPlayingPostsJsonWithKeyAndReadsTheCoverAnswer() = runTest {
        server.enqueue(MockResponse().setBody("""{"cover":"send"}"""))
        server.enqueue(MockResponse().setBody("""{"cover":"no"}"""))
        assertEquals(ApiResult.Ok(true), api().nowPlaying(message))
        val req = server.takeRequest()
        assertEquals("POST", req.method); assertEquals("/nowplaying", req.path)
        assertEquals(key, req.getHeader("X-Device-Key"))
        assertEquals(
            """{"state":"playing","album":"Kind of Blue","artist":"Miles Davis","title":"So What"}""",
            req.body.readUtf8(),
        )
        assertEquals(ApiResult.Ok(false), api().nowPlaying(message))
    }

    @Test fun remoteAndTimeLeftAreSentWhenKnown() = runTest {
        server.enqueue(MockResponse().setBody("""{"cover":"no"}"""))
        api().nowPlaying(message.copy(remote = true, leftMs = 90_000))
        assertEquals(
            """{"state":"playing","album":"Kind of Blue","artist":"Miles Davis","title":"So What",""" +
                """"remote":true,"leftMs":90000}""",
            server.takeRequest().body.readUtf8(),
        )
    }

    @Test fun nowPlayingMapsRefusals() = runTest {
        server.enqueue(MockResponse().setResponseCode(401).setBody("""{"error":"unauthorized"}"""))
        assertEquals(ApiResult.Unauthorized, api().nowPlaying(message))
        server.enqueue(MockResponse().setResponseCode(400).setBody("""{"error":"bad_json"}"""))
        assertEquals(ApiResult.BadRequest("bad_json"), api().nowPlaying(message))
        server.enqueue(MockResponse().setResponseCode(500))
        assertEquals(ApiResult.UnexpectedStatus(500), api().nowPlaying(message))
    }

    @Test fun phoneCoverSendsEncodedHeadersAndBody() = runTest {
        server.enqueue(MockResponse().setResponseCode(204))
        val jpeg = byteArrayOf(1, 2, 3, -1, -40)
        assertEquals(ApiResult.Ok(Unit), api().phoneCover(jpeg, "Café del Mar", "A & B"))
        val req = server.takeRequest()
        assertEquals("POST", req.method); assertEquals("/nowplaying/cover", req.path)
        assertEquals(key, req.getHeader("X-Device-Key"))
        assertEquals("Caf%C3%A9%20del%20Mar", req.getHeader("X-Album"))
        assertEquals("A%20%26%20B", req.getHeader("X-Artist"))
        assertTrue(req.getHeader("Content-Type")!!.startsWith("application/octet-stream"))
        assertEquals(jpeg.toList(), req.body.readByteArray().toList())
    }

    @Test fun phoneCoverRefusalsCarryTheirReason() = runTest {
        server.enqueue(MockResponse().setResponseCode(409).setBody("""{"error":"not_wanted"}"""))
        assertEquals(ApiResult.Refused(409, "not_wanted"), api().phoneCover(byteArrayOf(1), "a", "b"))
        server.enqueue(MockResponse().setResponseCode(503).setBody("""{"error":"low_memory"}"""))
        assertEquals(ApiResult.Refused(503, "low_memory"), api().phoneCover(byteArrayOf(1), "a", "b"))
    }
}
