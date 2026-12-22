package com.albumdisplay.app.settings

import android.content.Intent
import com.albumdisplay.app.api.DisplayApi
import com.albumdisplay.app.data.DeviceStore
import com.albumdisplay.app.data.LinkOutcome
import com.albumdisplay.app.data.SavedDisplay
import com.albumdisplay.app.domain.HealthLine
import com.albumdisplay.app.setup.SetupMessages
import com.albumdisplay.app.setup.SetupMode
import com.albumdisplay.app.spotify.SignInResult
import com.albumdisplay.app.spotify.SpotifyApps
import com.albumdisplay.app.spotify.SpotifySignIn
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableStateFlow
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
import java.io.IOException
import java.util.concurrent.CopyOnWriteArrayList

class SettingsViewModelTest {
    private lateinit var server: MockWebServer
    private val requests = CopyOnWriteArrayList<RecordedRequest>()
    private val created = mutableListOf<SettingsViewModel>()

    /** Records [events] in order: "request:..." as the display sees it, "clear" when the store is cleared. */
    private val events = CopyOnWriteArrayList<String>()

    @Volatile private var resetStatus = 202
    @Volatile private var deleteStatus = 204
    @Volatile private var spotifyAfterDelete = "not_linked"
    @Volatile private var spotifyNow = "linked"
    @Volatile private var newFields = ""
    @Volatile private var historyStatus = 200

    private val store = object : DeviceStore {
        val flow = MutableStateFlow<SavedDisplay?>(SavedDisplay("AlbumDisplay-3F2A", "h", "k"))
        override val saved: Flow<SavedDisplay?> = flow
        val dev = MutableStateFlow(false)
        @Volatile var devSaveFails = false
        override val developer: Flow<Boolean> = dev
        override suspend fun saveDeveloper(on: Boolean) {
            if (devSaveFails) throw IOException("disk full")
            dev.value = on
        }
        val phone = MutableStateFlow(false)
        val phoneSent = MutableStateFlow<Long?>(null)
        override val phoneLinkOn: Flow<Boolean> = phone
        override suspend fun savePhoneLink(on: Boolean) { phone.value = on }
        override val phoneLinkLastSentMs: Flow<Long?> = phoneSent
        override suspend fun save(d: SavedDisplay) { flow.value = d }
        override suspend fun clear() { events += "clear"; flow.value = null; phone.value = false; phoneSent.value = null; ownId.value = "" }
        val ownId = MutableStateFlow("")
        override val spotifyClientId: Flow<String> = ownId
        override suspend fun saveSpotifyClientId(id: String) { ownId.value = id }
    }

    private class FakeSignIn(var result: SignInResult) : SpotifySignIn {
        val asked = CopyOnWriteArrayList<String>()
        override fun intent(clientId: String): Intent { asked += clientId; return Intent() }
        override suspend fun finish(result: Intent?): SignInResult = this.result
    }

    @Before fun setUp() {
        server = MockWebServer()
        server.dispatcher = object : Dispatcher() {
            override fun dispatch(request: RecordedRequest): MockResponse {
                requests += request
                events += "request:${request.method} ${request.path}"
                return when ("${request.method} ${request.path}") {
                    "GET /info" -> MockResponse().setBody("""{"name":"AlbumDisplay-3F2A","firmware":"0.1.0","api":1,"setUp":true}""")
                    "GET /state" -> MockResponse().setBody(
                        """{"power":{"on":true,"reason":"schedule","manualOnRemainingS":0,"nextChange":null},"brightness":50,"cover":null,"spotify":"$spotifyNow","clockSynced":true,"lastError":""$newFields}""",
                    )
                    "GET /wifi/history" -> if (historyStatus == 200) {
                        val rssi = (0 until 120).joinToString(",") { if (it == 50) "-88" else "-60" }
                        val ok = (0 until 120).joinToString(",") { if (it in 94..99) "false" else "true" }
                        MockResponse().setBody("""{"minutes":120,"rssiMin":[$rssi],"ok":[$ok]}""")
                    } else MockResponse().setResponseCode(historyStatus)
                    "POST /spotify" -> MockResponse().setResponseCode(204)
                    "DELETE /spotify" -> {
                        if (deleteStatus == 204) spotifyNow = spotifyAfterDelete
                        MockResponse().setResponseCode(deleteStatus)
                    }
                    "POST /reset" -> MockResponse().setResponseCode(resetStatus)
                    else -> MockResponse().setResponseCode(404)
                }
            }
        }
        server.start()
    }

    @After fun tearDown() {
        created.forEach { runCatching { SettingsViewModel::class.java.getDeclaredMethod("onCleared").apply { isAccessible = true }.invoke(it) } }
        runCatching { server.shutdown() }
    }

    private lateinit var signIns: FakeSignIn

    private fun vm(
        signIn: SignInResult = SignInResult.Ok("refresh-token-xyz", SpotifyApps.builtIn),
        awaitLink: suspend (DisplayApi) -> LinkOutcome = { LinkOutcome.Linked },
    ): SettingsViewModel {
        val api = DisplayApi(DisplayApi.baseUrl("${server.hostName}:${server.port}"), "k", OkHttpClient())
        signIns = FakeSignIn(signIn)
        return SettingsViewModel({ api }, store, signIns, Dispatchers.Default, awaitLink, unlinkPollMs = 0)
            .also { created += it }
    }

    private fun SettingsViewModel.await(pred: (SettingsUi) -> Boolean): SettingsUi =
        runBlocking { withTimeout(5000) { ui.first(pred) } }

    private fun SettingsViewModel.nextEvent(): SettingsEvent = runBlocking { withTimeout(5000) { events.first() } }

    @Test fun refresh_shows_info_and_spotify_status() {
        val v = vm()
        v.refresh()
        val info = runBlocking { withTimeout(5000) { v.info.first { it != null } } }
        assertEquals("AlbumDisplay-3F2A", info!!.name)
        assertEquals("0.1.0", info.firmware)
        assertEquals("linked", v.await { it.spotify.isNotEmpty() }.spotify)
    }

    @Test fun resetClearsStoreAfterPost() {
        val v = vm()
        v.resetDisplay()
        assertEquals(SettingsEvent.DisplayGone, v.nextEvent())
        assertEquals(listOf("request:POST /reset", "clear"), events.toList())
        assertNull(store.flow.value)
    }

    @Test fun reset_failure_keeps_the_saved_display() {
        resetStatus = 500
        val v = vm()
        v.resetDisplay()
        val ui = v.await { !it.busy && it.error != null }
        assertEquals(SettingsMessages.RESET_FAILED, ui.error)
        assertNotNull(store.flow.value)
        assertFalse("clear" in events)
    }

    @Test fun forgetDoesNotCallDisplay() {
        val v = vm()
        v.forgetDisplay()
        assertEquals(SettingsEvent.DisplayGone, v.nextEvent())
        assertNull(store.flow.value)
        assertEquals(0, server.requestCount)
    }

    @Test fun changeWifi_opens_wifi_only_setup() {
        val v = vm()
        v.changeWifi()
        assertEquals(SettingsEvent.OpenSetup(SetupMode.WifiOnly), v.nextEvent())
        assertEquals(0, server.requestCount)
    }

    @Test fun settings_signin_cancel_keeps_message() {
        val v = vm(signIn = SignInResult.Cancelled)
        v.onSignInResult(null)
        val ui = v.await { !it.busy && it.error != null }
        assertEquals(SetupMessages.SIGNIN_DIDNT_FINISH, ui.error)
        assertEquals(0, server.requestCount)
    }

    @Test fun signin_failure_shows_the_same_message_and_sends_nothing() {
        val v = vm(signIn = SignInResult.Failed("boom"))
        v.onSignInResult(Intent())
        assertEquals(SetupMessages.SIGNIN_DIDNT_FINISH, v.await { !it.busy && it.error != null }.error)
        assertEquals(0, server.requestCount)
    }

    @Test fun relink_success_posts_the_token_and_reports_linked() {
        val v = vm()
        v.onSignInResult(Intent())
        val ui = v.await { !it.busy && it.notice != null }
        assertEquals(SettingsMessages.LINKED, ui.notice)
        val post = requests.single { it.method == "POST" && it.path == "/spotify" }
        assertTrue(post.body.readUtf8().contains("refresh-token-xyz"))
        assertFalse(ui.toString().contains("refresh-token-xyz"))
    }

    @Test fun relink_not_confirmed_shows_error_and_no_success() {
        for (outcome in listOf(LinkOutcome.Timeout, LinkOutcome.NeedsRelink, LinkOutcome.SaveFailed, LinkOutcome.Unauthorized)) {
            val v = vm(awaitLink = { outcome })
            v.onSignInResult(Intent())
            val ui = v.await { !it.busy && it.error != null }
            assertEquals(SetupMessages.LINK_FAILED, ui.error)
            assertNull(ui.notice)
        }
    }

    private val ownId = "0123456789abcdef0123456789abcdef"

    @Test fun relink_uses_the_remembered_app() = runBlocking {
        val v = vm()
        v.signInIntent()
        store.ownId.value = ownId
        v.signInIntent()
        v.signInIntent(SpotifyApps.builtIn)
        assertEquals(listOf(SpotifyApps.builtIn, ownId, SpotifyApps.builtIn), signIns.asked.toList())
    }

    @Test fun linking_with_an_own_app_remembers_it_and_closes_the_guide() {
        val v = vm(signIn = SignInResult.Ok("refresh-token-xyz", ownId))
        v.openOwnApp()
        assertTrue(v.ownAppOpen.value)
        v.onSignInResult(Intent())
        v.await { !it.busy && it.notice != null }
        assertEquals(ownId, store.ownId.value)
        assertFalse(v.ownAppOpen.value)
        assertTrue(requests.single { it.path == "/spotify" }.body.readUtf8().contains(ownId))
    }

    @Test fun linking_with_the_built_in_app_again_forgets_the_own_one() {
        store.ownId.value = ownId
        val v = vm()
        v.onSignInResult(Intent())
        v.await { !it.busy && it.notice != null }
        assertEquals("", store.ownId.value)
    }

    @Test fun a_link_that_fails_keeps_the_choice_and_the_guide() {
        val before = "f".repeat(32)
        store.ownId.value = before
        for (v in listOf(
            vm(signIn = SignInResult.Cancelled),
            vm(signIn = SignInResult.Ok("refresh-token-xyz", ownId), awaitLink = { LinkOutcome.NeedsRelink }),
        )) {
            v.openOwnApp()
            v.onSignInResult(null)
            v.await { !it.busy && it.error != null }
            assertEquals(before, store.ownId.value)
            assertTrue(v.ownAppOpen.value)
        }
    }

    @Test fun an_own_app_the_display_took_without_answering_is_remembered() {
        val v = vm(signIn = SignInResult.Ok("refresh-token-xyz", ownId), awaitLink = { LinkOutcome.Timeout })
        v.onSignInResult(Intent())
        v.await { !it.busy && it.error != null }
        assertEquals(ownId, store.ownId.value)
    }

    @Test fun the_guide_cannot_be_left_while_linking() {
        val answer = kotlinx.coroutines.CompletableDeferred<LinkOutcome>()
        val v = vm(awaitLink = { answer.await() })
        v.openOwnApp()
        v.onSignInResult(Intent())
        v.await { it.busy }
        v.closeOwnApp()
        assertTrue(v.ownAppOpen.value)
        answer.complete(LinkOutcome.Linked)
        v.await { !it.busy }
        assertFalse(v.ownAppOpen.value)
    }

    @Test fun opening_the_guide_clears_an_old_message() {
        deleteStatus = 500
        val v = vm()
        v.unlinkSpotify()
        v.await { !it.busy && it.error != null }
        v.openOwnApp()
        assertNull(v.ui.value.error)
        v.closeOwnApp()
        assertFalse(v.ownAppOpen.value)
    }

    @Test fun unlink_sends_delete_and_refreshes_status() {
        val v = vm()
        v.unlinkSpotify()
        val ui = v.await { !it.busy && it.notice != null }
        assertTrue(requests.any { it.method == "DELETE" && it.path == "/spotify" })
        assertEquals("not_linked", ui.spotify)
    }

    @Test fun unlink_failure_shows_error() {
        deleteStatus = 500
        val v = vm()
        v.unlinkSpotify()
        assertEquals(SettingsMessages.UNLINK_FAILED, v.await { !it.busy && it.error != null }.error)
    }

    private val newStateFields =
        ""","wifi":{"rssi":-71,"quality":"fair","bssid":"aa:bb:cc:dd:ee:ff","channel":6,"drops":2,"rejoins":1,""" +
            """"lastDrop":"beacon_timeout","sinceOkS":3,"probeOk":true},"uptimeS":11520,"lastReset":"power_on",""" +
            """"heap":{"free":41000,"largest":30000,"minFree":21000},"poll":{"ok":5123,"failed":17,"opened":5140,"reused":0}"""

    private val spec = listOf(
        HealthLine("Wi-Fi signal -71 dBm (fair) · channel 6 · access point aa:bb:cc:dd:ee:ff"),
        HealthLine("Dropped 2 times since power-on · last reason: beacon timeout"),
        HealthLine("Re-joined by itself 1 time since power-on"),
        HealthLine("Last got through 3 s ago · probe answered by router: yes"),
        HealthLine("Last 2 hours: weakest -88 dBm · longest gap 6 min, 20 min ago"),
        HealthLine("Running for 3 h 12 min · last start: power on"),
        HealthLine("Memory free 41 KB, largest block 30 KB, lowest 21 KB · " +
            "Spotify checks 5123 ok, 17 failed, 5140 new connections, 0 reused"),
    )

    @Test fun healthLinesFromStateAndHistory() {
        newFields = newStateFields
        store.dev.value = true
        val v = vm()
        runBlocking { withTimeout(5000) { v.refresh().join() } }
        assertEquals(spec, v.health.value)
        assertTrue(requests.any { it.path == "/wifi/history" })
    }

    @Test fun oldFirmwareShowsNoHealthAndAsksNoHistory() {
        store.dev.value = true
        val v = vm()
        runBlocking { withTimeout(5000) { v.refresh().join() } }
        assertEquals("linked", v.ui.value.spotify)
        assertEquals(emptyList<HealthLine>(), v.health.value)
        assertTrue(requests.none { it.path == "/wifi/history" })
    }

    @Test fun historyFailureKeepsTheOtherLines() {
        newFields = newStateFields
        historyStatus = 404
        store.dev.value = true
        val v = vm()
        runBlocking { withTimeout(5000) { v.refresh().join() } }
        val lines = v.health.value
        assertEquals(spec.filterNot { it.text.startsWith("Last 2 hours") }, lines)
        assertTrue(lines.none { it.text.startsWith("Last 2 hours") })
        assertEquals("linked", v.ui.value.spotify)
        assertNull(v.ui.value.error)
    }

    private fun SettingsViewModel.awaitDeveloper(on: Boolean) =
        runBlocking { withTimeout(5000) { developer.first { it == on } } }

    @Test fun developerOffByDefaultShowsNoHealthAndAsksNoHistory() {
        newFields = newStateFields
        val v = vm()
        runBlocking { withTimeout(5000) { v.refresh().join() } }
        assertFalse(v.developer.value)
        assertEquals("linked", v.ui.value.spotify)
        assertEquals(emptyList<HealthLine>(), v.health.value)
        assertTrue(requests.none { it.path == "/wifi/history" })
    }

    @Test fun turningDeveloperOnSavesItAndFetchesTheLines() {
        newFields = newStateFields
        val v = vm()
        runBlocking { withTimeout(5000) { v.setDeveloper(true).join() } }
        v.awaitDeveloper(true)
        assertTrue(store.dev.value)
        assertEquals(spec, v.health.value)
    }

    @Test fun turningDeveloperOffSavesItAndSendsNothing() {
        store.dev.value = true
        val v = vm()
        v.awaitDeveloper(true)
        runBlocking { withTimeout(5000) { v.setDeveloper(false).join() } }
        v.awaitDeveloper(false)
        assertFalse(store.dev.value)
        assertTrue(requests.isEmpty())
    }

    @Test fun developerChoiceIsRememberedByTheNextScreen() {
        val first = vm()
        runBlocking { withTimeout(5000) { first.setDeveloper(true).join() } }
        vm().awaitDeveloper(true)
    }

    @Test fun failedDeveloperSaveSaysSoAndLeavesTheSwitch() {
        store.devSaveFails = true
        val v = vm()
        runBlocking { withTimeout(5000) { v.setDeveloper(true).join() } }
        assertEquals(SetupMessages.UNEXPECTED, v.ui.value.error)
        assertFalse(v.developer.value)
        assertTrue(requests.isEmpty())
    }

    private fun SettingsViewModel.awaitPhone(pred: (PhoneLinkUi) -> Boolean): PhoneLinkUi =
        runBlocking { withTimeout(5000) { phoneLink.first(pred) } }

    @Test fun phone_link_is_off_by_default() {
        val v = vm()
        v.setSystemChecks(accessGranted = true, batteryOptimised = false)
        assertEquals(PhoneLinkUi(PhoneLinkStatus.Off, batteryOptimised = false), v.awaitPhone { true })
    }

    @Test fun phone_link_on_without_access_needs_access() {
        val v = vm()
        v.setSystemChecks(accessGranted = false, batteryOptimised = true)
        v.setPhoneLink(true)
        assertEquals(
            PhoneLinkUi(PhoneLinkStatus.NeedsAccess, batteryOptimised = true),
            v.awaitPhone { it.status == PhoneLinkStatus.NeedsAccess },
        )
        assertTrue(store.phone.value)
    }

    @Test fun phone_link_off_ignores_missing_access() {
        val v = vm()
        v.setSystemChecks(accessGranted = false, batteryOptimised = false)
        assertEquals(PhoneLinkStatus.Off, v.awaitPhone { true }.status)
    }

    @Test fun phone_link_working_carries_the_last_sent_time() {
        val v = vm()
        v.setSystemChecks(accessGranted = true, batteryOptimised = false)
        v.setPhoneLink(true)
        assertEquals(PhoneLinkStatus.Working(null), v.awaitPhone { it.status is PhoneLinkStatus.Working }.status)
        store.phoneSent.value = 12_345L
        assertEquals(PhoneLinkStatus.Working(12_345L), v.awaitPhone { it.status == PhoneLinkStatus.Working(12_345L) }.status)
    }

    @Test fun granting_access_while_on_moves_to_working() {
        val v = vm()
        v.setSystemChecks(accessGranted = false, batteryOptimised = false)
        v.setPhoneLink(true)
        v.awaitPhone { it.status == PhoneLinkStatus.NeedsAccess }
        v.setSystemChecks(accessGranted = true, batteryOptimised = false)
        assertEquals(PhoneLinkStatus.Working(null), v.awaitPhone { it.status is PhoneLinkStatus.Working }.status)
    }

    @Test fun forgetting_the_display_turns_the_phone_link_off() {
        val v = vm()
        v.setSystemChecks(accessGranted = true, batteryOptimised = false)
        v.setPhoneLink(true)
        v.awaitPhone { it.status is PhoneLinkStatus.Working }
        v.forgetDisplay()
        assertEquals(SettingsEvent.DisplayGone, v.nextEvent())
        assertEquals(PhoneLinkStatus.Off, v.awaitPhone { it.status == PhoneLinkStatus.Off }.status)
    }

    @Test fun status_text_for_each_state() {
        val now = 10_000_000L
        assertEquals("Off", phoneLinkStatusText(PhoneLinkStatus.Off, now))
        assertEquals("Needs notification access", phoneLinkStatusText(PhoneLinkStatus.NeedsAccess, now))
        assertEquals("Working, nothing sent yet", phoneLinkStatusText(PhoneLinkStatus.Working(null), now))
        assertEquals("Working, last sent 0 s ago", phoneLinkStatusText(PhoneLinkStatus.Working(now), now))
        assertEquals("Working, last sent 12 s ago", phoneLinkStatusText(PhoneLinkStatus.Working(now - 12_999), now))
        assertEquals("Working, last sent 59 s ago", phoneLinkStatusText(PhoneLinkStatus.Working(now - 59_999), now))
        assertEquals("Working, last sent 1 min ago", phoneLinkStatusText(PhoneLinkStatus.Working(now - 60_000), now))
        assertEquals("Working, last sent 3 min ago", phoneLinkStatusText(PhoneLinkStatus.Working(now - 200_000), now))
        assertEquals("Working, last sent 59 min ago", phoneLinkStatusText(PhoneLinkStatus.Working(now - 3_599_000), now))
        assertEquals("Working, last sent 1 h ago", phoneLinkStatusText(PhoneLinkStatus.Working(now - 3_600_000), now))
        assertEquals("Working, last sent 5 h ago", phoneLinkStatusText(PhoneLinkStatus.Working(now - 5 * 3_600_000L - 1), now))
        // A clock that went backwards never shows a negative age.
        assertEquals("Working, last sent 0 s ago", phoneLinkStatusText(PhoneLinkStatus.Working(now + 5_000), now))
    }
}
