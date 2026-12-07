package com.albumdisplay.app.update

import kotlinx.coroutines.test.runTest
import okhttp3.OkHttpClient
import okhttp3.mockwebserver.MockResponse
import okhttp3.mockwebserver.MockWebServer
import okhttp3.mockwebserver.SocketPolicy
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.File

class DownloaderTest {
    @get:Rule val tmp = TemporaryFolder()
    private lateinit var server: MockWebServer
    private lateinit var dir: File
    private val body = ByteArray(200_000) { (it * 31).toByte() }
    private val goodHash = hashOf(body)

    private fun hashOf(bytes: ByteArray): String =
        java.security.MessageDigest.getInstance("SHA-256").digest(bytes).joinToString("") { "%02x".format(it) }

    @Before fun setUp() {
        server = MockWebServer(); server.start()
        dir = File(tmp.root, "updates")
    }
    @After fun tearDown() { runCatching { server.shutdown() } }

    private fun downloader() = Downloader(OkHttpClient(), dir)
    private fun url() = server.url("/fw.bin")
    private fun serve(bytes: ByteArray) = server.enqueue(MockResponse().setBody(okio.Buffer().write(bytes)))

    @Test fun sha256OfAbc() {
        val f = tmp.newFile(); f.writeText("abc")
        assertEquals("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", sha256Hex(f))
    }

    @Test fun happyPathWritesFileAndReportsProgressEndingAtOne() = runTest {
        serve(body)
        val progress = mutableListOf<Float>()
        val r = downloader().fetch(url(), "fw.bin", body.size.toLong(), goodHash) { progress += it }
        assertEquals(DownloadResult.Ok(File(dir, "fw.bin")), r)
        assertTrue(File(dir, "fw.bin").readBytes().contentEquals(body))
        assertFalse(File(dir, "fw.bin.part").exists())
        assertEquals(1f, progress.last(), 0f)
        assertTrue(progress.all { it in 0f..1f })
        assertEquals(progress.sorted(), progress)
    }

    @Test fun bodyOneByteShortIsCorruptAndLeavesNothing() = runTest {
        serve(body.copyOf(body.size - 1))
        val r = downloader().fetch(url(), "fw.bin", body.size.toLong(), goodHash) {}
        assertEquals(DownloadResult.Corrupt, r)
        assertFalse(File(dir, "fw.bin").exists())
        assertFalse(File(dir, "fw.bin.part").exists())
    }

    @Test fun rightSizeWrongContentIsCorrupt() = runTest {
        val wrong = body.copyOf().also { it[10] = (it[10] + 1).toByte() }
        serve(wrong)
        val r = downloader().fetch(url(), "fw.bin", body.size.toLong(), goodHash) {}
        assertEquals(DownloadResult.Corrupt, r)
        assertFalse(File(dir, "fw.bin").exists())
        assertFalse(File(dir, "fw.bin.part").exists())
    }

    @Test fun longerResponseIsCorruptAndNotReadWithoutBound() = runTest {
        serve(body + ByteArray(500_000))
        val r = downloader().fetch(url(), "fw.bin", body.size.toLong(), goodHash) {}
        assertEquals(DownloadResult.Corrupt, r)
        assertFalse(File(dir, "fw.bin").exists())
        assertFalse(File(dir, "fw.bin.part").exists())
    }

    @Test fun staleFileWithWrongHashIsReplaced() = runTest {
        dir.mkdirs()
        File(dir, "fw.bin").writeBytes(ByteArray(body.size) { 7 })
        serve(body)
        val r = downloader().fetch(url(), "fw.bin", body.size.toLong(), goodHash) {}
        assertEquals(DownloadResult.Ok(File(dir, "fw.bin")), r)
        assertTrue(File(dir, "fw.bin").readBytes().contentEquals(body))
        assertEquals(1, server.requestCount)
    }

    @Test fun leftoverPartFileIsOverwritten() = runTest {
        dir.mkdirs()
        File(dir, "fw.bin.part").writeBytes(ByteArray(body.size * 2) { 9 })
        serve(body)
        val r = downloader().fetch(url(), "fw.bin", body.size.toLong(), goodHash) {}
        assertEquals(DownloadResult.Ok(File(dir, "fw.bin")), r)
        assertTrue(File(dir, "fw.bin").readBytes().contentEquals(body))
        assertFalse(File(dir, "fw.bin.part").exists())
    }

    @Test fun cachedGoodFileMakesNoRequestAndReportsDone() = runTest {
        dir.mkdirs()
        File(dir, "fw.bin").writeBytes(body)
        val progress = mutableListOf<Float>()
        val r = downloader().fetch(url(), "fw.bin", body.size.toLong(), goodHash) { progress += it }
        assertEquals(DownloadResult.Ok(File(dir, "fw.bin")), r)
        assertEquals(0, server.requestCount)
        assertEquals(1f, progress.last(), 0f)
    }

    @Test fun http500IsFailedAndLeavesNothing() = runTest {
        server.enqueue(MockResponse().setResponseCode(500))
        val r = downloader().fetch(url(), "fw.bin", body.size.toLong(), goodHash) {}
        assertEquals(DownloadResult.Failed, r)
        assertFalse(File(dir, "fw.bin").exists())
        assertFalse(File(dir, "fw.bin.part").exists())
    }

    @Test fun connectionDroppedMidBodyIsFailedAndLeavesNothing() = runTest {
        server.enqueue(
            MockResponse().setBody(okio.Buffer().write(body))
                .setSocketPolicy(SocketPolicy.DISCONNECT_DURING_RESPONSE_BODY),
        )
        val r = downloader().fetch(url(), "fw.bin", body.size.toLong(), goodHash) {}
        assertEquals(DownloadResult.Failed, r)
        assertFalse(File(dir, "fw.bin").exists())
        assertFalse(File(dir, "fw.bin.part").exists())
    }

    @Test fun unreachableServerIsFailed() = runTest {
        val u = url()
        server.shutdown()
        val r = downloader().fetch(u, "fw.bin", body.size.toLong(), goodHash) {}
        assertEquals(DownloadResult.Failed, r)
    }

    @Test fun fetchLeavesOtherFilesAlone() = runTest {
        dir.mkdirs()
        File(dir, "other.apk").writeBytes(byteArrayOf(1))
        serve(body)
        downloader().fetch(url(), "fw.bin", body.size.toLong(), goodHash) {}
        assertTrue(File(dir, "other.apk").exists())
    }

    @Test fun pruneKeepsNamedFilesAndRemovesOthersAndPartLeftovers() {
        dir.mkdirs()
        File(dir, "keep.apk").writeBytes(byteArrayOf(1))
        File(dir, "keep.bin").writeBytes(byteArrayOf(2))
        File(dir, "old.apk").writeBytes(byteArrayOf(3))
        File(dir, "keep.bin.part").writeBytes(byteArrayOf(4))
        val sub = File(dir, "sub").apply { mkdirs() }
        File(sub, "inner.txt").writeBytes(byteArrayOf(5))
        downloader().prune(setOf("keep.apk", "keep.bin"))
        assertTrue(File(dir, "keep.apk").exists())
        assertTrue(File(dir, "keep.bin").exists())
        assertFalse(File(dir, "old.apk").exists())
        assertFalse(File(dir, "keep.bin.part").exists())
        assertTrue(File(sub, "inner.txt").exists())
    }

    @Test fun pruneToleratesMissingDir() {
        assertFalse(dir.exists())
        downloader().prune(setOf("a"))
        assertFalse(dir.exists())
    }
}
