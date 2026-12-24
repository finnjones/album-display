package com.albumdisplay.app.update

import kotlinx.coroutines.test.runTest
import okhttp3.OkHttpClient
import okhttp3.mockwebserver.MockResponse
import okhttp3.mockwebserver.MockWebServer
import okhttp3.mockwebserver.SocketPolicy
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test

private class MemoryUpdateStore(var saved: Pair<Long, String>? = null) : UpdateStore {
    override suspend fun load() = saved
    override suspend fun save(checkedAtMs: Long, json: String) { saved = checkedAtMs to json }
}

class UpdateCheckerTest {
    private lateinit var server: MockWebServer
    private val store = MemoryUpdateStore()
    private var clock = 1_000_000L
    private val sixHours = 6L * 60 * 60 * 1000
    private val path = "/finnjones/album-display/releases/latest/download/manifest.json"

    private fun manifestJson(
        manifest: Int = 1, tag: String = "r2", appFile: String = "AlbumDisplay.apk",
        fwFile: String = "albumdisplay-firmware.bin", signature: String? = "c".repeat(88),
    ) = """{"manifest":$manifest,"tag":"$tag","app":{"versionCode":2,"versionName":"0.2.0","file":"$appFile","size":67136173,"sha256":"${"a".repeat(64)}"},"firmware":{"build":2,"version":"0.2.0","file":"$fwFile","size":1499744,"sha256":"${"b".repeat(64)}"${if (signature != null) ""","signature":"$signature"""" else ""}}}"""

    private val expected = ReleaseManifest(
        1, "r2",
        AppEntry(2, "0.2.0", "AlbumDisplay.apk", 67136173, "a".repeat(64)),
        FirmwareEntry(2, "0.2.0", "albumdisplay-firmware.bin", 1499744, "b".repeat(64), "c".repeat(88)),
    )

    @Before fun setUp() { server = MockWebServer(); server.start() }
    @After fun tearDown() { runCatching { server.shutdown() } }

    private fun checker(client: OkHttpClient = OkHttpClient()) =
        UpdateChecker(client, server.url("/"), "finnjones/album-display", store) { clock }

    @Test fun goodManifestIsReadAndStored() = runTest {
        server.enqueue(MockResponse().setBody(manifestJson()))
        assertEquals(CheckResult.Ready(expected, 1_000_000L), checker().check(false))
        assertEquals(path, server.takeRequest().path)
        assertEquals(1_000_000L, store.saved?.first)
    }

    @Test fun secondCheckWithinSixHoursUsesStoredManifest() = runTest {
        server.enqueue(MockResponse().setBody(manifestJson()))
        val c = checker()
        c.check(false)
        clock += sixHours - 1
        assertEquals(CheckResult.Ready(expected, 1_000_000L), c.check(false))
        assertEquals(1, server.requestCount)
    }

    @Test fun checksAgainAfterSixHours() = runTest {
        server.enqueue(MockResponse().setBody(manifestJson()))
        server.enqueue(MockResponse().setBody(manifestJson()))
        val c = checker()
        c.check(false)
        clock += sixHours + 1
        val r = c.check(false) as CheckResult.Ready
        assertEquals(2, server.requestCount)
        assertEquals(clock, r.checkedAtMs)
    }

    @Test fun forceAlwaysRequests() = runTest {
        server.enqueue(MockResponse().setBody(manifestJson()))
        server.enqueue(MockResponse().setBody(manifestJson()))
        val c = checker()
        c.check(true); c.check(true)
        assertEquals(2, server.requestCount)
    }

    @Test fun notFoundHtmlFails() = runTest {
        server.enqueue(MockResponse().setResponseCode(404).setBody("<html>Not Found</html>"))
        assertEquals(CheckResult.Failed, checker().check(false))
    }

    @Test fun htmlWith200Fails() = runTest {
        server.enqueue(MockResponse().setBody("<html>hello</html>"))
        assertEquals(CheckResult.Failed, checker().check(false))
    }

    @Test fun truncatedJsonFails() = runTest {
        server.enqueue(MockResponse().setBody(manifestJson().dropLast(40)))
        assertEquals(CheckResult.Failed, checker().check(false))
        assertEquals(null, store.saved)
    }

    @Test fun missingSignatureFails() = runTest {
        server.enqueue(MockResponse().setBody(manifestJson(signature = null)))
        assertEquals(CheckResult.Failed, checker().check(false))
    }

    @Test fun newerManifestFormatIsTooNew() = runTest {
        server.enqueue(MockResponse().setBody("""{"manifest":2,"something":"new"}"""))
        assertEquals(CheckResult.TooNew(1_000_000L), checker().check(false))
        assertEquals(null, store.saved)
    }

    @Test fun redirectIsFollowed() = runTest {
        server.enqueue(MockResponse().setResponseCode(302).setHeader("Location", server.url("/elsewhere/manifest.json").toString()))
        server.enqueue(MockResponse().setBody(manifestJson()))
        assertEquals(CheckResult.Ready(expected, 1_000_000L), checker().check(false))
        assertEquals(path, server.takeRequest().path)
        assertEquals("/elsewhere/manifest.json", server.takeRequest().path)
    }

    @Test fun networkFailureWhenForcedFailsEvenWithStored() = runTest {
        store.saved = 1_000_000L - sixHours - 5 to manifestJson()
        server.enqueue(MockResponse().setSocketPolicy(SocketPolicy.DISCONNECT_AT_START))
        assertEquals(CheckResult.Failed, checker(OkHttpClient.Builder().retryOnConnectionFailure(false).build()).check(true))
    }

    @Test fun networkFailureWhenNotForcedReturnsStored() = runTest {
        val at = 1_000_000L - sixHours - 5
        store.saved = at to manifestJson()
        server.enqueue(MockResponse().setSocketPolicy(SocketPolicy.DISCONNECT_AT_START))
        assertEquals(CheckResult.Ready(expected, at), checker(OkHttpClient.Builder().retryOnConnectionFailure(false).build()).check(false))
    }

    @Test fun networkFailureWithNothingStoredFails() = runTest {
        server.enqueue(MockResponse().setSocketPolicy(SocketPolicy.DISCONNECT_AT_START))
        assertEquals(CheckResult.Failed, checker(OkHttpClient.Builder().retryOnConnectionFailure(false).build()).check(false))
    }

    @Test fun secondBoardsFirmwareIsReadAndItsFileNameChecked() = runTest {
        fun withS3(file: String) = manifestJson().dropLast(1) +
            ""","firmwareEsp32S3":{"build":2,"version":"0.2.0","file":"$file","size":9,"sha256":"${"d".repeat(64)}","signature":"s3sig"}}"""
        server.enqueue(MockResponse().setBody(withS3("albumdisplay-firmware-esp32-s3.bin")))
        val ready = checker().check(true) as CheckResult.Ready
        assertEquals("s3sig", ready.manifest.firmwareEsp32S3?.signature)
        assertEquals(expected.firmware, ready.manifest.firmware)
        server.enqueue(MockResponse().setBody(withS3("../evil.bin")))
        assertEquals(CheckResult.Failed, checker().check(true))
    }

    @Test fun unsafeFileNamesFail() = runTest {
        for (bad in listOf("../evil.apk", "a/b.apk", "..", "a\\b")) {
            server.enqueue(MockResponse().setBody(manifestJson(appFile = bad.replace("\\", "\\\\"))))
            assertEquals(bad, CheckResult.Failed, checker().check(true))
            server.enqueue(MockResponse().setBody(manifestJson(fwFile = bad.replace("\\", "\\\\"))))
            assertEquals(bad, CheckResult.Failed, checker().check(true))
        }
        server.enqueue(MockResponse().setBody(manifestJson(tag = "../r2")))
        assertEquals(CheckResult.Failed, checker().check(true))
        assertTrue(store.saved == null)
    }

    @Test fun assetUrlPath() {
        assertEquals("/finnjones/album-display/releases/download/r2/AlbumDisplay.apk", checker().assetUrl("r2", "AlbumDisplay.apk").encodedPath)
    }
}
