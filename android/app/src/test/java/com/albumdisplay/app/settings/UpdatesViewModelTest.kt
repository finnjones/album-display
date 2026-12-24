package com.albumdisplay.app.settings

import com.albumdisplay.app.api.DisplayApi
import com.albumdisplay.app.update.ApkInstaller
import com.albumdisplay.app.update.AppUpdate
import com.albumdisplay.app.update.DisplayUpdate
import com.albumdisplay.app.update.Downloader
import com.albumdisplay.app.update.UpdateChecker
import com.albumdisplay.app.update.UpdateOutcome
import com.albumdisplay.app.update.UpdateStore
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withTimeout
import okhttp3.OkHttpClient
import okhttp3.mockwebserver.Dispatcher
import okhttp3.mockwebserver.MockResponse
import okhttp3.mockwebserver.MockWebServer
import okhttp3.mockwebserver.RecordedRequest
import okhttp3.mockwebserver.SocketPolicy
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.File
import java.security.MessageDigest
import java.util.concurrent.CopyOnWriteArrayList

class UpdatesViewModelTest {
    @get:Rule val tmp = TemporaryFolder()

    private lateinit var github: MockWebServer
    private lateinit var display: MockWebServer
    private val created = mutableListOf<UpdatesViewModel>()
    private val displayRequests = CopyOnWriteArrayList<String>()
    private val githubRequests = CopyOnWriteArrayList<String>()

    private val apkBytes = "apk-bytes-0123456789".toByteArray()
    private val fwBytes = "firmware-bytes-0123456789".toByteArray()
    private val s3Bytes = "esp32-s3-firmware-bytes".toByteArray()

    @Volatile private var manifestBody: String? = null
    @Volatile private var apkServed = apkBytes
    @Volatile private var githubDown = false
    @Volatile private var displayBuild: Int? = 2
    @Volatile private var displayFirmware = "0.2.0"
    @Volatile private var displayBoard: String? = null
    @Volatile private var uploaded: String? = null
    @Volatile private var updateReply = "ok"   // ok | refused | drop | busy
    /** Replies for the first POSTs in order; later POSTs use [updateReply]. */
    @Volatile private var updateScript: List<String> = emptyList()
    @Volatile private var nowMs = 1_000L
    @Volatile private var awaitArgs: Pair<Int, Int>? = null
    @Volatile private var phaseAtApkRequest: UpdatePhase? = null
    @Volatile private var phaseAtUpload: UpdatePhase? = null
    @Volatile private var phaseAtAwait: UpdatePhase? = null
    @Volatile private var vmRef: UpdatesViewModel? = null

    private class Installer : ApkInstaller {
        val installed = CopyOnWriteArrayList<File>()
        override fun install(apk: File) { installed += apk }
    }
    private val installer = Installer()
    private val pagesOpened = java.util.concurrent.atomic.AtomicInteger()

    private val memoryStore = object : UpdateStore {
        var saved: Pair<Long, String>? = null
        override suspend fun load() = saved
        override suspend fun save(checkedAtMs: Long, json: String) { saved = checkedAtMs to json }
    }

    private fun sha(b: ByteArray) = MessageDigest.getInstance("SHA-256").digest(b).joinToString("") { "%02x".format(it) }

    private fun manifest(manifestVersion: Int = 1, appCode: Int = 3, fwBuild: Int = 3) = """
        {"manifest":$manifestVersion,"tag":"v0.3.0",
         "app":{"versionCode":$appCode,"versionName":"0.3.0","file":"app.apk","size":${apkBytes.size},"sha256":"${sha(apkBytes)}"},
         "firmware":{"build":$fwBuild,"version":"0.3.0","file":"fw.bin","size":${fwBytes.size},"sha256":"${sha(fwBytes)}","signature":"sig-abc"}}
    """.trimIndent()

    private fun manifestBothBoards() = manifest().dropLast(1) +
        ""","firmwareEsp32S3":{"build":3,"version":"0.3.0","file":"fw-s3.bin","size":${s3Bytes.size},"sha256":"${sha(s3Bytes)}","signature":"sig-s3"}}"""

    @Before fun setUp() {
        manifestBody = manifest()
        github = MockWebServer()
        github.dispatcher = object : Dispatcher() {
            override fun dispatch(request: RecordedRequest): MockResponse {
                githubRequests += request.path.orEmpty()
                if (githubDown) return MockResponse().setResponseCode(500)
                return when (request.path) {
                    "/o/r/releases/latest/download/manifest.json" -> MockResponse().setBody(manifestBody ?: "")
                    "/o/r/releases/download/v0.3.0/app.apk" -> {
                        phaseAtApkRequest = vmRef?.ui?.value?.phase
                        MockResponse().setBody(okio.Buffer().write(apkServed))
                    }
                    "/o/r/releases/download/v0.3.0/fw.bin" -> { phaseAtFwRequest = vmRef?.ui?.value?.phase; MockResponse().setBody(okio.Buffer().write(fwBytes)) }
                    "/o/r/releases/download/v0.3.0/fw-s3.bin" -> MockResponse().setBody(okio.Buffer().write(s3Bytes))
                    else -> MockResponse().setResponseCode(404)
                }
            }
        }
        github.start()
        display = MockWebServer()
        display.dispatcher = object : Dispatcher() {
            override fun dispatch(request: RecordedRequest): MockResponse {
                displayRequests += "${request.method} ${request.path}"
                return when ("${request.method} ${request.path}") {
                    "GET /info" -> {
                        val b = displayBuild?.let { ""","build":$it""" }.orEmpty()
                        MockResponse().setBody("""{"name":"AlbumDisplay-3F2A","firmware":"$displayFirmware","api":1,"setUp":true$b${displayBoard?.let { ""","board":"$it"""" }.orEmpty()}}""")
                    }
                    "POST /update" -> {
                        phaseAtUpload = vmRef?.ui?.value?.phase
                        uploaded = request.body.readUtf8()
                        val n = displayRequests.count { it == "POST /update" } - 1
                        when (updateScript.getOrNull(n) ?: updateReply) {
                            "busy" -> MockResponse().setResponseCode(409).setBody("""{"error":"busy"}""")
                            "refused" -> MockResponse().setResponseCode(422).setBody("""{"error":"bad_signature"}""")
                            "drop" -> MockResponse().setSocketPolicy(SocketPolicy.DISCONNECT_AFTER_REQUEST)
                            // The display took the file and restarted into it, but the reply never arrived.
                            "drop_applied" -> {
                                displayBuild = 3; displayFirmware = "0.3.0"
                                MockResponse().setSocketPolicy(SocketPolicy.DISCONNECT_AFTER_REQUEST)
                            }
                            "unauthorized" -> MockResponse().setResponseCode(401).setBody("""{"error":"unauthorized"}""")
                            else -> MockResponse().setResponseCode(200)
                        }
                    }
                    else -> MockResponse().setResponseCode(404)
                }
            }
        }
        display.start()
    }

    @After fun tearDown() {
        created.forEach { runCatching { UpdatesViewModel::class.java.getDeclaredMethod("onCleared").apply { isAccessible = true }.invoke(it) } }
        runCatching { github.shutdown() }
        runCatching { display.shutdown() }
    }

    private fun vm(
        savedDisplay: Boolean = true,
        await: suspend (suspend () -> com.albumdisplay.app.api.ApiResult<com.albumdisplay.app.api.Info>, Int, Int) -> UpdateOutcome = { _, target, previous ->
            awaitArgs = target to previous
            phaseAtAwait = vmRef?.ui?.value?.phase
            displayBuild = target; displayFirmware = "0.3.0"
            UpdateOutcome.Updated
        },
    ): UpdatesViewModel {
        val client = OkHttpClient()
        val checker = UpdateChecker(client, github.url("/"), "o/r", memoryStore) { nowMs }
        val downloader = Downloader(client, File(tmp.root, "updates"))
        val api = DisplayApi(DisplayApi.baseUrl("${display.hostName}:${display.port}"), "k", client)
        return UpdatesViewModel(
            checker, downloader, installer, { if (savedDisplay) api else null },
            appVersionCode = 2, appVersionName = "0.2.0", dispatcher = Dispatchers.Default, await = await, sendRetries = 2, retryDelayMs = 0,
            openReleasePage = { pagesOpened.incrementAndGet() },
        ).also { created += it; vmRef = it }
    }

    private fun UpdatesViewModel.await(pred: (UpdatesUi) -> Boolean): UpdatesUi =
        runBlocking { withTimeout(5000) { ui.first(pred) } }

    private fun UpdatesViewModel.refreshed(force: Boolean = false): UpdatesUi {
        refresh(force)
        return await { !it.busy }
    }

    private fun UpdatesViewModel.finished(): UpdatesUi = await { !it.busy }

    private fun uploads() = displayRequests.count { it == "POST /update" }

    @Test fun refresh_fills_versions_and_both_statuses() {
        val ui = vm().refreshed()
        assertEquals("0.2.0", ui.appVersion)
        assertEquals("0.3.0", ui.latestApp)
        assertEquals(AppUpdate.Available, ui.app)
        assertEquals("0.2.0", ui.displayVersion)
        assertEquals("0.3.0", ui.latestDisplay)
        assertEquals(DisplayUpdate.Available, ui.display)
        assertEquals(1_000L, ui.checkedAtMs)
        assertNull(ui.error)
        assertEquals(UpdatePhase.Idle, ui.phase)
    }

    @Test fun refresh_without_saved_display_keeps_display_unknown_but_app_works() {
        val ui = vm(savedDisplay = false).refreshed()
        assertEquals(AppUpdate.Available, ui.app)
        assertEquals(DisplayUpdate.Unknown, ui.display)
        assertNull(ui.displayVersion)
        assertEquals("0.3.0", ui.latestDisplay)
    }

    @Test fun too_new_manifest_says_update_the_app_and_offers_only_that() {
        manifestBody = manifest(manifestVersion = 2)
        val ui = vm().refreshed(force = true)
        assertEquals(UpdateMessages.TOO_OLD, ui.error)
        assertEquals(AppUpdate.Available, ui.app)
        assertEquals(DisplayUpdate.Unknown, ui.display)
        assertNull(ui.latestDisplay)
    }

    @Test fun forced_check_failure_shows_message_and_unforced_stays_silent() {
        githubDown = true
        assertEquals(UpdateMessages.CHECK_FAILED, vm().refreshed(force = true).error)
        val quiet = vm().refreshed(force = false)
        assertNull(quiet.error)
        assertNull(quiet.message)
        assertNull(quiet.app)
    }

    @Test fun failed_silent_refresh_keeps_what_was_known() {
        val v = vm()
        v.refreshed(force = true)
        githubDown = true
        val ui = v.refreshed(force = true)
        assertEquals(UpdateMessages.CHECK_FAILED, ui.error)
        assertEquals("0.3.0", ui.latestApp)
        assertEquals(DisplayUpdate.Available, ui.display)
    }

    @Test fun updateApp_downloads_then_hands_the_file_to_the_installer() {
        val v = vm()
        v.refreshed()
        v.updateApp()
        val ui = v.finished()
        assertEquals(UpdateMessages.INSTALL_HANDED_OVER, ui.message)
        assertNull(ui.error)
        assertEquals(UpdatePhase.Downloading(UpdatePhase.WHAT_APP, 0f), phaseAtApkRequest)
        assertEquals(1, installer.installed.size)
        assertEquals(File(tmp.root, "updates/app.apk"), installer.installed.single())
        assertEquals(apkBytes.toList(), installer.installed.single().readBytes().toList())
    }

    @Test fun corrupt_download_is_reported_and_never_installed() {
        apkServed = "something else entirely".toByteArray()
        val v = vm()
        v.refreshed()
        v.updateApp()
        assertEquals(UpdateMessages.DOWNLOAD_CORRUPT, v.finished().error)
        assertTrue(installer.installed.isEmpty())
    }

    @Test fun failed_download_is_reported_and_never_installed() {
        val v = vm()
        v.refreshed()
        githubDown = true
        v.updateApp()
        assertEquals(UpdateMessages.DOWNLOAD_FAILED, v.finished().error)
        assertTrue(installer.installed.isEmpty())
    }

    @Test fun updateDisplay_happy_path_goes_through_every_phase_and_ends_up_to_date() {
        val v = vm()
        v.refreshed()
        v.updateDisplay()
        val ui = v.finished()
        assertEquals(UpdatePhase.Downloading(UpdatePhase.WHAT_DISPLAY, 0f), phaseAtFwRequest)
        assertTrue(phaseAtUpload is UpdatePhase.Sending)
        assertEquals(UpdatePhase.Restarting, phaseAtAwait)
        assertEquals(UpdateMessages.DISPLAY_UPDATED, ui.message)
        assertNull(ui.error)
        assertEquals(DisplayUpdate.UpToDate, ui.display)
        assertEquals("0.3.0", ui.displayVersion)
        assertEquals(1, uploads())
        assertEquals(3 to 2, awaitArgs)
    }

    @Test fun each_board_is_sent_its_own_firmware() {
        manifestBody = manifestBothBoards()
        for ((board, bytes) in listOf(null to fwBytes, "esp32" to fwBytes, "esp32-s3" to s3Bytes)) {
            displayBoard = board; displayBuild = 2; displayFirmware = "0.2.0"
            val v = vm()
            assertEquals(DisplayUpdate.Available, v.refreshed(force = true).display)
            v.updateDisplay()
            assertEquals(UpdateMessages.DISPLAY_UPDATED, v.finished().message)
            assertEquals(String(bytes), uploaded)
        }
    }

    @Test fun board_the_release_has_no_file_for_is_told_so_and_sent_nothing() {
        displayBoard = "esp32-s3"
        val v = vm()
        assertEquals(DisplayUpdate.NotInRelease, v.refreshed().display)
        v.updateDisplay()
        assertEquals(UpdateMessages.NOT_IN_RELEASE, v.finished().error)
        assertEquals(0, uploads())
    }

    @Test fun refused_update_names_the_reason_and_is_not_retried() {
        updateReply = "refused"
        val v = vm()
        v.refreshed()
        v.updateDisplay()
        assertEquals("The display refused the update (bad_signature).", v.finished().error)
        assertEquals(1, uploads())
    }

    private fun sendWithLostReplies(outcome: UpdateOutcome, script: List<String> = emptyList()): UpdatesUi {
        updateReply = "drop"
        updateScript = script
        val v = vm(await = { _, _, _ -> outcome.also { if (it == UpdateOutcome.Updated) { displayBuild = 3; displayFirmware = "0.3.0" } } })
        v.refreshed()
        v.updateDisplay()
        return v.finished()
    }

    @Test fun lost_replies_then_new_build_seen_is_a_normal_success() {
        val ui = sendWithLostReplies(UpdateOutcome.Updated)
        assertEquals(UpdateMessages.DISPLAY_UPDATED, ui.message)
        assertNull(ui.error)
        assertEquals(DisplayUpdate.UpToDate, ui.display)
        assertEquals("0.3.0", ui.displayVersion)
        assertEquals(3, uploads())
        assertEquals(UpdatePhase.Idle, ui.phase)
    }

    @Test fun lost_reply_then_info_shows_the_new_build_stops_without_sending_again() {
        val ui = sendWithLostReplies(UpdateOutcome.Updated, script = listOf("drop_applied"))
        assertEquals(UpdateMessages.DISPLAY_UPDATED, ui.message)
        assertNull(ui.error)
        assertEquals(1, uploads())
    }

    @Test fun lost_reply_and_info_still_old_sends_again() {
        val ui = sendWithLostReplies(UpdateOutcome.Updated, script = listOf("drop", "ok"))
        assertEquals(UpdateMessages.DISPLAY_UPDATED, ui.message)
        assertEquals(2, uploads())
    }

    @Test fun rejected_key_while_sending_says_so_and_is_not_retried() {
        updateReply = "unauthorized"
        val v = vm()
        v.refreshed()
        v.updateDisplay()
        assertEquals(UpdateMessages.DISPLAY_KEY_REJECTED, v.finished().error)
        assertEquals(1, uploads())
    }

    @Test fun busy_on_a_retry_after_a_lost_reply_waits_and_succeeds() {
        val ui = sendWithLostReplies(UpdateOutcome.Updated, script = listOf("drop", "busy"))
        assertEquals(UpdateMessages.DISPLAY_UPDATED, ui.message)
        assertNull(ui.error)
        assertEquals(DisplayUpdate.UpToDate, ui.display)
        assertEquals(2, uploads())
    }

    @Test fun lost_replies_and_old_build_still_there_is_send_failed() {
        val ui = sendWithLostReplies(UpdateOutcome.RolledBack)
        assertEquals(UpdateMessages.SEND_FAILED, ui.error)
        assertEquals(3, uploads())
        assertEquals(UpdatePhase.Idle, ui.phase)
    }

    @Test fun lost_replies_and_no_answer_is_no_answer() {
        val ui = sendWithLostReplies(UpdateOutcome.NoAnswer)
        assertEquals(UpdateMessages.DISPLAY_NO_ANSWER, ui.error)
        assertEquals(3, uploads())
    }

    @Test fun busy_on_the_first_upload_is_a_refusal_without_waiting() {
        updateReply = "busy"
        var awaited = 0
        val v = vm(await = { _, _, _ -> awaited++; UpdateOutcome.Updated })
        v.refreshed()
        v.updateDisplay()
        assertEquals("The display refused the update (busy).", v.finished().error)
        assertEquals(1, uploads())
        assertEquals(0, awaited)
    }

    @Test fun stale_too_old_error_is_cleared_by_a_later_good_unforced_check() {
        manifestBody = manifest(manifestVersion = 2)
        val v = vm()
        assertEquals(UpdateMessages.TOO_OLD, v.refreshed(force = true).error)
        manifestBody = manifest()
        nowMs += 7L * 60 * 60 * 1000
        val ui = v.refreshed(force = false)
        assertNull(ui.error)
        assertEquals("0.3.0", ui.latestApp)
        assertEquals(nowMs, ui.checkedAtMs)
    }

    @Test fun rolled_back_is_reported() {
        val v = vm(await = { _, _, _ -> UpdateOutcome.RolledBack })
        v.refreshed()
        v.updateDisplay()
        val ui = v.finished()
        assertEquals(UpdateMessages.DISPLAY_ROLLED_BACK, ui.error)
        assertEquals(DisplayUpdate.Available, ui.display)
    }

    @Test fun no_answer_is_reported() {
        val v = vm(await = { _, _, _ -> UpdateOutcome.NoAnswer })
        v.refreshed()
        v.updateDisplay()
        assertEquals(UpdateMessages.DISPLAY_NO_ANSWER, v.finished().error)
    }

    @Test fun no_saved_display_says_unreachable_and_sends_nothing() {
        val v = vm(savedDisplay = false)
        v.refreshed()
        v.updateDisplay()
        assertEquals(UpdateMessages.DISPLAY_UNREACHABLE, v.finished().error)
        assertEquals(0, uploads())
        assertFalse(githubRequests.any { it.endsWith("fw.bin") })
    }

    @Test fun display_that_does_not_answer_says_unreachable() {
        val v = vm()
        v.refreshed()
        display.shutdown()
        v.updateDisplay()
        assertEquals(UpdateMessages.DISPLAY_UNREACHABLE, v.finished().error)
    }

    @Test fun needs_cable_display_does_nothing() {
        displayBuild = null
        val v = vm()
        assertEquals(DisplayUpdate.NeedsCable, v.refreshed().display)
        displayRequests.clear(); githubRequests.clear()
        v.updateDisplay()
        assertEquals(UpdatePhase.Idle, v.ui.value.phase)
        assertNull(v.ui.value.error)
        assertTrue(displayRequests.isEmpty())
        assertTrue(githubRequests.isEmpty())
    }

    @Test fun calls_while_busy_are_ignored() {
        val gate = java.util.concurrent.CountDownLatch(1)
        val v = vm(await = { _, target, _ ->
            gate.await()
            displayBuild = target; displayFirmware = "0.3.0"
            UpdateOutcome.Updated
        })
        v.refreshed()
        v.updateDisplay()
        v.await { it.phase == UpdatePhase.Restarting }
        val checksBefore = githubRequests.size
        v.refresh(true)
        v.updateApp()
        v.updateDisplay()
        assertEquals(UpdatePhase.Restarting, v.ui.value.phase)
        gate.countDown()
        v.finished()
        assertEquals(checksBefore, githubRequests.size)
        assertTrue(installer.installed.isEmpty())
        assertEquals(1, uploads())
    }

    private fun downloadRequests() = githubRequests.filter { it.contains("/releases/download/") }

    @Test fun too_new_with_nothing_stored_opens_the_release_page_instead_of_downloading() {
        manifestBody = manifest(manifestVersion = 2)
        val v = vm()
        v.refreshed(force = true)
        v.updateApp()
        val ui = v.finished()
        assertEquals(1, pagesOpened.get())
        assertTrue(downloadRequests().isEmpty())
        assertTrue(installer.installed.isEmpty())
        assertEquals(UpdateMessages.OPENED_RELEASE_PAGE, ui.message)
        assertEquals(UpdatePhase.Idle, ui.phase)
        assertEquals(AppUpdate.Available, ui.app)
    }

    @Test fun too_new_after_a_good_check_does_not_use_the_old_manifest() {
        val v = vm()
        v.refreshed(force = true)
        manifestBody = manifest(manifestVersion = 2)
        v.refreshed(force = true)
        v.updateApp()
        assertEquals(UpdateMessages.OPENED_RELEASE_PAGE, v.finished().message)
        assertEquals(1, pagesOpened.get())
        assertTrue(downloadRequests().isEmpty())
        assertTrue(installer.installed.isEmpty())
    }

    @Test fun a_good_check_after_too_new_goes_back_to_normal() {
        manifestBody = manifest(manifestVersion = 2)
        val v = vm()
        v.refreshed(force = true)
        manifestBody = manifest()
        v.refreshed(force = true)
        v.updateApp()
        assertEquals(UpdateMessages.INSTALL_HANDED_OVER, v.finished().message)
        assertEquals(0, pagesOpened.get())
        assertEquals(1, installer.installed.size)
    }

    @Test fun update_display_does_nothing_when_the_release_is_unreadable() {
        val v = vm()
        v.refreshed(force = true)
        manifestBody = manifest(manifestVersion = 2)
        v.refreshed(force = true)
        displayRequests.clear(); githubRequests.clear()
        v.updateDisplay()
        assertEquals(UpdatePhase.Idle, v.ui.value.phase)
        assertEquals(DisplayUpdate.Unknown, v.ui.value.display)
        assertEquals(UpdateMessages.TOO_OLD, v.ui.value.error)
        assertTrue(displayRequests.isEmpty())
        assertTrue(githubRequests.isEmpty())
    }

    @Test fun phase_is_idle_after_every_ending() {
        val v = vm()
        v.refreshed()
        v.updateApp()
        assertEquals(UpdatePhase.Idle, v.finished().phase)
        v.updateDisplay()
        assertEquals(UpdatePhase.Idle, v.finished().phase)
        githubDown = true
        assertEquals(UpdatePhase.Idle, v.refreshed(true).phase)
    }

    @Volatile private var phaseAtFwRequest: UpdatePhase? = null
}
