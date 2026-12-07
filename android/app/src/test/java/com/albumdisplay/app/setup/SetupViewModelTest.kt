package com.albumdisplay.app.setup

import android.content.Intent
import com.albumdisplay.app.api.ApiJson
import com.albumdisplay.app.api.DisplayApi
import com.albumdisplay.app.api.Settings
import com.albumdisplay.app.data.DeviceStore
import com.albumdisplay.app.data.DisplayFinder
import com.albumdisplay.app.data.FoundDisplay
import com.albumdisplay.app.data.LinkOutcome
import com.albumdisplay.app.data.SavedDisplay
import com.albumdisplay.app.domain.defaultSchedule
import com.albumdisplay.app.spotify.SignInResult
import com.albumdisplay.app.spotify.SpotifySignIn
import com.albumdisplay.app.time.posixTzFor
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.awaitCancellation
import kotlinx.coroutines.test.StandardTestDispatcher
import kotlinx.coroutines.test.advanceTimeBy
import kotlinx.coroutines.test.runTest
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.emptyFlow
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.flowOf
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withTimeout
import okhttp3.OkHttpClient
import okhttp3.mockwebserver.Dispatcher
import okhttp3.mockwebserver.MockResponse
import okhttp3.mockwebserver.MockWebServer
import okhttp3.mockwebserver.RecordedRequest
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import java.time.ZoneId

private const val KEY = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"
private const val KEY2 = "fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210"
private const val SSID = "AlbumDisplay-3F2A"
private val ZONE = ZoneId.of("Australia/Sydney")

private class FakeProvisioner : Provisioner {
    val calls = mutableListOf<String>()
    var hotspots = listOf(SSID)
    var join = true
    var session = true
    var networks = listOf("Home", "Neighbour")
    val sendResults = ArrayDeque<ProvResult>(listOf(ProvResult.Ok))
    var key: String? = KEY
    var hangScan = false
    var throwOnJoin = false
    var locationOn = true
    override fun locationEnabled(): Boolean = locationOn
    override suspend fun scanHotspots(): List<String> { calls += "scanHotspots"; if (hangScan) awaitCancellation(); return hotspots }
    override suspend fun joinHotspot(ssid: String, password: String): Boolean { calls += "join:$ssid:$password"; if (throwOnJoin) throw SecurityException("no permission"); linkUp = join; return join }
    override suspend fun startSession(pop: String): Boolean { calls += "session:$pop"; return session && linkUp }
    override suspend fun scanNetworks(): List<String> { calls += "scan"; return networks }
    override suspend fun sendWifi(ssid: String, password: String): ProvResult {
        calls += "send:$ssid:$password"
        wifiSent = true
        if (!linkUp) return ProvResult.Failed
        val r = if (sendResults.size > 1) sendResults.removeFirst() else sendResults.first()
        // The library drops the hotspot link on every failure result as well as on success.
        if (r != ProvResult.Ok) linkUp = false
        return r
    }
    var linkUp = false
    /** Faithful to the library: once Wi-Fi has been sent the session and hotspot link are gone, so the read fails. */
    var wifiSent = false
    override suspend fun readDeviceKey(): String? { calls += "readKey"; return if (wifiSent) null else key }
    override fun leaveHotspot() { calls += "leave" }
}

private class FakeStore(initial: SavedDisplay? = null) : DeviceStore {
    val flow = MutableStateFlow(initial)
    override val saved: Flow<SavedDisplay?> = flow
    override suspend fun save(d: SavedDisplay) { flow.value = d }
    override suspend fun clear() { flow.value = null }
}

private class FakeSignIn(var result: SignInResult) : SpotifySignIn {
    var finished = 0
    override fun intent(): Intent = Intent()
    override suspend fun finish(result: Intent?): SignInResult { finished++; return this.result }
}

class SetupViewModelTest {
    private lateinit var server: MockWebServer
    private val requests = mutableListOf<RecordedRequest>()
    private var settingsResponse = MockResponse().setResponseCode(200)
        .setBody("""{"brightness":42,"tz":"UTC0","schedule":{"enabled":false,"everyday":{"off":"23:00","on":"06:00"},"weekend":null}}""")
    private var putCode = 204

    @Before fun setUp() {
        server = MockWebServer()
        server.dispatcher = object : Dispatcher() {
            override fun dispatch(request: RecordedRequest): MockResponse {
                requests += request
                return when ("${request.method} ${request.path}") {
                    "GET /settings" -> settingsResponse
                    "PUT /settings" -> MockResponse().setResponseCode(putCode)
                    "POST /spotify" -> MockResponse().setResponseCode(204)
                    else -> MockResponse().setResponseCode(404)
                }
            }
        }
        server.start()
    }

    @After fun tearDown() { runCatching { server.shutdown() } }

    private val scopes = mutableListOf<CoroutineScope>()
    private fun vm(
        mode: SetupMode = SetupMode.Full,
        prov: FakeProvisioner = FakeProvisioner(),
        store: FakeStore = FakeStore(),
        signIn: FakeSignIn = FakeSignIn(SignInResult.Ok("R")),
        found: List<FoundDisplay> = listOf(FoundDisplay(SSID, "10.0.0.7")),
        link: LinkOutcome = LinkOutcome.Linked,
    ): SetupViewModel {
        val scope = CoroutineScope(Dispatchers.Default).also { scopes += it }
        val finder = object : DisplayFinder {
            override fun find(timeoutMs: Long): Flow<FoundDisplay> = if (found.isEmpty()) emptyFlow() else flowOf(*found.toTypedArray())
        }
        return SetupViewModel(
            mode = mode, provisioner = prov, finder = finder, store = store, signIn = signIn,
            apiFactory = { _, key -> DisplayApi(server.url("/"), key, OkHttpClient()) },
            zone = { ZONE }, findTimeoutMs = 300, awaitLink = { link }, scope = scope,
        )
    }

    private fun SetupViewModel.await(pred: (SetupStep) -> Boolean): SetupStep =
        runBlocking { withTimeout(5000) { step.first(pred) } }

    private fun SetupViewModel.toPickWifi(): SetupViewModel {
        submitLabel("hotspotpw", "pop123")
        await { it is SetupStep.PickWifi }
        return this
    }

    private fun SetupViewModel.toSignIn(): SetupViewModel {
        toPickWifi(); chooseWifi("Home", "homepw")
        await { it is SetupStep.SignIn }
        return this
    }

    @Test fun happyPathReachesDone() {
        val prov = FakeProvisioner(); val store = FakeStore()
        val vm = vm(prov = prov, store = store).toSignIn()
        assertEquals(SavedDisplay(SSID, "10.0.0.7", KEY), store.flow.value)
        vm.onSignInResult(null)
        val confirm = vm.await { it is SetupStep.ScheduleConfirm } as SetupStep.ScheduleConfirm
        assertEquals(defaultSchedule(), confirm.schedule)
        vm.confirmSchedule()
        assertEquals(SetupStep.Done, vm.await { it == SetupStep.Done })
        val put = requests.first { it.method == "PUT" }
        assertEquals(KEY, put.getHeader("X-Device-Key"))
        val body = ApiJson.decodeFromString<Settings>(put.body.readUtf8())
        assertEquals(Settings(42, posixTzFor(ZONE), defaultSchedule()), body)
        // the key is read inside the secure session, before Wi-Fi is sent (the library drops the link on success)
        assertEquals(
            listOf("scanHotspots", "join:$SSID:hotspotpw", "session:pop123", "readKey", "scan", "send:Home:homepw", "leave"),
            prov.calls,
        )
    }

    @Test fun brightness_defaults_to_60_when_settings_cannot_be_read() {
        settingsResponse = MockResponse().setResponseCode(500)
        val vm = vm().toSignIn()
        vm.onSignInResult(null); vm.await { it is SetupStep.ScheduleConfirm }
        vm.confirmSchedule(); vm.await { it == SetupStep.Done }
        val body = ApiJson.decodeFromString<Settings>(requests.first { it.method == "PUT" }.body.readUtf8())
        assertEquals(60, body.brightness)
    }

    @Test fun schedule_put_failure_stays_with_error() {
        putCode = 400
        val vm = vm().toSignIn()
        vm.onSignInResult(null); vm.await { it is SetupStep.ScheduleConfirm }
        vm.confirmSchedule()
        val s = vm.await { it is SetupStep.ScheduleConfirm && it.error != null } as SetupStep.ScheduleConfirm
        assertEquals(SetupMessages.SCHEDULE_FAILED, s.error)
    }

    @Test fun wrong_wifi_password_stays_on_pick() {
        val prov = FakeProvisioner().apply { sendResults.clear(); sendResults += ProvResult.WrongPassword; sendResults += ProvResult.Ok }
        val vm = vm(prov = prov).toPickWifi()
        vm.chooseWifi("Home", "bad")
        val s = vm.await { it is SetupStep.PickWifi && it.error != null } as SetupStep.PickWifi
        assertEquals("That Wi-Fi password didn't work. Try again.", s.error)
        assertEquals(listOf("Home", "Neighbour"), s.networks)
        assertTrue("hotspot must stay joined", "leave" !in prov.calls)
        vm.chooseWifi("Home", "good")
        vm.await { it is SetupStep.SignIn }
        assertTrue(prov.calls.contains("send:Home:good"))
    }

    @Test fun retry_after_failed_wifi_rejoins_hotspot_and_reopens_session_first() {
        val prov = FakeProvisioner().apply { sendResults.clear(); sendResults += ProvResult.WrongPassword; sendResults += ProvResult.Ok }
        val vm = vm(prov = prov).toPickWifi()
        vm.chooseWifi("Home", "bad")
        vm.await { it is SetupStep.PickWifi && it.error != null }
        vm.chooseWifi("Home", "good")
        vm.await { it is SetupStep.SignIn }
        assertEquals(
            listOf(
                "scanHotspots", "join:$SSID:hotspotpw", "session:pop123", "readKey", "scan", "send:Home:bad",
                "join:$SSID:hotspotpw", "session:pop123", "send:Home:good", "leave",
            ),
            prov.calls,
        )
    }

    @Test fun rejoin_refused_on_retry_returns_to_label() {
        val prov = FakeProvisioner().apply { sendResults.clear(); sendResults += ProvResult.WrongPassword }
        val vm = vm(prov = prov).toPickWifi()
        vm.chooseWifi("Home", "bad")
        vm.await { it is SetupStep.PickWifi && it.error != null }
        prov.join = false
        vm.chooseWifi("Home", "good")
        val s = vm.await { it is SetupStep.EnterLabel && it.error != null } as SetupStep.EnterLabel
        assertEquals(SetupMessages.JOIN_REFUSED, s.error)
        assertEquals(1, prov.calls.count { it.startsWith("send") })
    }

    @Test fun rejoin_refused_after_scan_uses_scan_wording() {
        val prov = FakeProvisioner().apply { sendResults.clear(); sendResults += ProvResult.Failed }
        val vm = vm(prov = prov)
        vm.onScanned(ScanResult.Code("AD1;3F2A;pop1;hotpw1"))
        vm.await { it is SetupStep.PickWifi }
        vm.chooseWifi("Home", "x")
        vm.await { it is SetupStep.PickWifi && it.error != null }
        prov.join = false
        vm.chooseWifi("Home", "x")
        assertEquals(SetupMessages.SCAN_JOIN_REFUSED, (vm.await { it is SetupStep.EnterLabel && it.error != null } as SetupStep.EnterLabel).error)
    }

    @Test fun rejoin_wrong_setup_code_on_retry_returns_to_label() {
        val prov = FakeProvisioner().apply { sendResults.clear(); sendResults += ProvResult.NetworkNotFound }
        val vm = vm(prov = prov).toPickWifi()
        vm.chooseWifi("Nope", "x")
        vm.await { it is SetupStep.PickWifi && it.error != null }
        prov.session = false
        vm.chooseWifi("Home", "x")
        assertEquals(SetupMessages.WRONG_POP, (vm.await { it is SetupStep.EnterLabel && it.error != null } as SetupStep.EnterLabel).error)
    }

    @Test fun nothing_is_rejoined_after_cancel() {
        val prov = FakeProvisioner().apply { sendResults.clear(); sendResults += ProvResult.WrongPassword }
        val vm = vm(prov = prov).toPickWifi()
        vm.chooseWifi("Home", "bad")
        vm.await { it is SetupStep.PickWifi && it.error != null }
        vm.cancel()
        vm.chooseWifi("Home", "x")
        assertEquals(1, prov.calls.count { it.startsWith("join") })
    }

    @Test fun network_not_found_and_failed_have_plain_messages() {
        val prov = FakeProvisioner().apply { sendResults.clear(); sendResults += ProvResult.NetworkNotFound; sendResults += ProvResult.Failed }
        val vm = vm(prov = prov).toPickWifi()
        vm.chooseWifi("Nope", "x")
        assertEquals(SetupMessages.NETWORK_NOT_FOUND, (vm.await { it is SetupStep.PickWifi && it.error != null } as SetupStep.PickWifi).error)
        vm.chooseWifi("Home", "x")
        assertEquals(SetupMessages.WIFI_FAILED, (vm.await { it is SetupStep.PickWifi && it.error == SetupMessages.WIFI_FAILED } as SetupStep.PickWifi).error)
    }

    @Test fun hotspot_join_refused_returns_to_step() {
        val prov = FakeProvisioner().apply { join = false }
        val vm = vm(prov = prov)
        vm.submitLabel("wrong", "pop")
        val s = vm.await { it is SetupStep.EnterLabel && it.error != null } as SetupStep.EnterLabel
        assertEquals("Couldn't join the display's network. Check the password on the label.", s.error)
        assertTrue("leave" in prov.calls)
        // retry works
        prov.join = true
        vm.submitLabel("right", "pop")
        vm.await { it is SetupStep.PickWifi }
    }

    @Test fun no_hotspot_found_returns_to_label_with_message() {
        val vm = vm(prov = FakeProvisioner().apply { hotspots = emptyList() })
        vm.submitLabel("pw", "pop")
        assertEquals(SetupMessages.NO_HOTSPOT, (vm.await { it is SetupStep.EnterLabel && it.error != null } as SetupStep.EnterLabel).error)
    }

    @Test fun permission_denied_returns_to_label() {
        val vm = vm()
        vm.onPermissionDenied()
        assertEquals(SetupMessages.PERMISSION, (vm.step.value as SetupStep.EnterLabel).error)
    }

    @Test fun wrong_pop_returns_to_label() {
        val prov = FakeProvisioner().apply { session = false }
        val vm = vm(prov = prov)
        vm.submitLabel("pw", "bad")
        val s = vm.await { it is SetupStep.EnterLabel && it.error != null } as SetupStep.EnterLabel
        assertEquals("That setup code didn't work.", s.error)
        assertTrue("leave" in prov.calls)
    }

    @Test fun signin_cancel_stays_on_signin() {
        val signIn = FakeSignIn(SignInResult.Cancelled)
        val vm = vm(signIn = signIn).toSignIn()
        vm.onSignInResult(null)
        val s = vm.await { it is SetupStep.SignIn && it.error != null } as SetupStep.SignIn
        assertEquals("Sign-in didn't finish.", s.error)
        assertTrue("nothing sent to the display", requests.none { it.path == "/spotify" || it.method == "PUT" })
    }

    @Test fun signin_failure_stays_on_signin_and_retry_links() {
        val signIn = FakeSignIn(SignInResult.Failed("boom"))
        val vm = vm(signIn = signIn).toSignIn()
        vm.onSignInResult(null)
        vm.await { it is SetupStep.SignIn && it.error != null }
        assertTrue(requests.none { it.path == "/spotify" })
        signIn.result = SignInResult.Ok("R2")
        vm.onSignInResult(null)
        vm.await { it is SetupStep.ScheduleConfirm }
        assertEquals(1, requests.count { it.path == "/spotify" })
    }

    @Test fun link_not_confirmed_stays_on_signin_with_retry_message() {
        val vm = vm(link = LinkOutcome.SaveFailed).toSignIn()
        vm.onSignInResult(null)
        val s = vm.await { it is SetupStep.SignIn && it.error != null } as SetupStep.SignIn
        assertEquals(SetupMessages.LINK_FAILED, s.error)
        assertEquals(1, requests.count { it.path == "/spotify" })
    }

    @Test fun display_not_found_after_wifi() {
        val store = FakeStore()
        val vm = vm(store = store, found = emptyList())
        vm.submitLabel("pw", "pop"); vm.await { it is SetupStep.PickWifi }
        vm.chooseWifi("Home", "pw")
        val s = vm.await { it is SetupStep.FindingDisplay && it.error != null } as SetupStep.FindingDisplay
        assertEquals("The display joined Wi-Fi but this phone can't see it. Is the phone on the same network?", s.error)
        assertEquals(null, store.flow.value)
    }

    @Test fun display_found_after_retry() {
        val prov = FakeProvisioner()
        val found = mutableListOf<FoundDisplay>()
        val finder = object : DisplayFinder { override fun find(timeoutMs: Long): Flow<FoundDisplay> = flowOf(*found.toTypedArray()) }
        val scope = CoroutineScope(Dispatchers.Default).also { scopes += it }
        val vm = SetupViewModel(SetupMode.Full, prov, finder, FakeStore(), FakeSignIn(SignInResult.Ok("R")),
            { _, k -> DisplayApi(server.url("/"), k, OkHttpClient()) }, { ZONE }, 200, 15_000, { LinkOutcome.Linked }, scope)
        vm.submitLabel("pw", "pop"); vm.await { it is SetupStep.PickWifi }
        vm.chooseWifi("Home", "pw")
        vm.await { it is SetupStep.FindingDisplay && it.error != null }
        found += FoundDisplay(SSID, "10.0.0.8")
        vm.retryFind()
        vm.await { it is SetupStep.SignIn }
    }

    @Test fun wifiOnlyModeSkipsSignIn() {
        val store = FakeStore(SavedDisplay(SSID, "10.0.0.1", KEY))
        val vm = vm(mode = SetupMode.WifiOnly, store = store)
        vm.submitLabel("pw", "pop"); vm.await { it is SetupStep.PickWifi }
        vm.chooseWifi("Home", "pw")
        vm.await { it == SetupStep.Done }
        assertEquals(SavedDisplay(SSID, "10.0.0.7", KEY), store.flow.value)
        assertEquals(0, server.requestCount)
    }

    @Test fun wifiOnly_different_key_replaces_saved_key() {
        val store = FakeStore(SavedDisplay(SSID, "10.0.0.1", KEY))
        val vm = vm(mode = SetupMode.WifiOnly, store = store, prov = FakeProvisioner().apply { key = KEY2 })
        vm.submitLabel("pw", "pop"); vm.await { it is SetupStep.PickWifi }
        vm.chooseWifi("Home", "pw")
        vm.await { it == SetupStep.Done }
        assertEquals(KEY2, store.flow.value?.deviceKey)
    }

    @Test fun key_unreadable_returns_to_label_in_full_mode_before_wifi_is_sent() {
        val prov = FakeProvisioner().apply { key = null }
        val vm = vm(prov = prov)
        vm.submitLabel("pw", "pop")
        val s = vm.await { it is SetupStep.EnterLabel && it.error != null } as SetupStep.EnterLabel
        assertEquals(SetupMessages.NO_KEY, s.error)
        assertEquals(2, prov.calls.count { it == "readKey" })
        assertTrue(prov.calls.none { it.startsWith("send") })
        assertTrue("leave" in prov.calls)
    }

    @Test fun key_is_never_read_after_wifi_is_sent() {
        val prov = FakeProvisioner()
        vm(prov = prov).toSignIn()
        val i = prov.calls.indexOfFirst { it.startsWith("send") }
        assertTrue(prov.calls.indexOf("readKey") in 0 until i)
        assertTrue(prov.calls.drop(i).none { it == "readKey" })
    }

    @Test fun wifiOnly_key_unreadable_completes_with_saved_key() {
        val store = FakeStore(SavedDisplay(SSID, "10.0.0.1", KEY))
        val prov = FakeProvisioner().apply { key = null }
        val vm = vm(mode = SetupMode.WifiOnly, store = store, prov = prov)
        vm.submitLabel("pw", "pop"); vm.await { it is SetupStep.PickWifi }
        vm.chooseWifi("Home", "pw")
        vm.await { it == SetupStep.Done }
        assertEquals(SavedDisplay(SSID, "10.0.0.7", KEY), store.flow.value)
    }

    @Test fun permissions_by_sdk() {
        val loc = listOf("android.permission.ACCESS_FINE_LOCATION", "android.permission.ACCESS_COARSE_LOCATION")
        assertEquals(loc + "android.permission.NEARBY_WIFI_DEVICES", requiredSetupPermissions(34))
        assertEquals(loc + "android.permission.NEARBY_WIFI_DEVICES", requiredSetupPermissions(33))
        assertEquals(loc, requiredSetupPermissions(32))
        assertEquals(loc, requiredSetupPermissions(29))
    }

    @Test fun permission_text_mentions_location() {
        assertEquals("Allow location and nearby Wi-Fi access so the app can find the display's network.", SetupMessages.PERMISSION)
    }

    @Test fun location_off_shows_message_and_does_not_scan() {
        val prov = FakeProvisioner().apply { locationOn = false }
        val vm = vm(prov = prov)
        vm.submitLabel("pw", "pop")
        val s = vm.await { it is SetupStep.EnterLabel && it.error != null } as SetupStep.EnterLabel
        assertEquals("Turn on Location in your phone's settings so the app can find the display's network.", s.error)
        assertTrue(s.locationOff)
        assertTrue("scanHotspots" !in prov.calls)
    }

    @Test fun empty_scan_shows_no_hotspot_and_name_field() {
        val vm = vm(prov = FakeProvisioner().apply { hotspots = emptyList() })
        vm.submitLabel("pw", "pop")
        val s = vm.await { it is SetupStep.EnterLabel && it.error != null } as SetupStep.EnterLabel
        assertEquals(SetupMessages.NO_HOTSPOT, s.error)
        assertTrue(s.showNameField)
    }

    @Test fun typed_name_joins_without_scanning() {
        val prov = FakeProvisioner().apply { hotspots = emptyList(); locationOn = false }
        val vm = vm(prov = prov)
        vm.submitLabel("pw", "pop", "  AlbumDisplay-4254 ")
        vm.await { it is SetupStep.PickWifi }
        assertTrue("scanHotspots" !in prov.calls)
        assertTrue("join:AlbumDisplay-4254:pw" in prov.calls)
    }

    @Test fun name_field_stays_after_typed_name_join_refused() {
        val prov = FakeProvisioner().apply { join = false }
        val vm = vm(prov = prov)
        vm.submitLabel("pw", "pop", "AlbumDisplay-4245")
        val s = vm.await { it is SetupStep.EnterLabel && it.error != null } as SetupStep.EnterLabel
        assertEquals(SetupMessages.JOIN_REFUSED, s.error)
        assertTrue(s.showNameField)
    }

    @Test fun name_field_stays_for_location_off_after_no_hotspot() {
        val prov = FakeProvisioner().apply { hotspots = emptyList() }
        val vm = vm(prov = prov)
        vm.submitLabel("pw", "pop")
        vm.await { it is SetupStep.EnterLabel && it.error == SetupMessages.NO_HOTSPOT }
        prov.locationOn = false
        vm.submitLabel("pw", "pop")
        val s = vm.await { it is SetupStep.EnterLabel && it.error == SetupMessages.LOCATION_OFF } as SetupStep.EnterLabel
        assertTrue(s.showNameField)
        vm.onPermissionDenied()
        assertTrue((vm.step.value as SetupStep.EnterLabel).showNameField)
    }

    @Test fun prefix_only_name_is_rejected() {
        val prov = FakeProvisioner()
        val vm = vm(prov = prov)
        vm.submitLabel("pw", "pop", "AlbumDisplay-")
        val s = vm.await { it is SetupStep.EnterLabel && it.error != null } as SetupStep.EnterLabel
        assertEquals(SetupMessages.PREFIX_REQUIRED, s.error)
        assertTrue(prov.calls.none { it.startsWith("join") || it == "scanHotspots" })
    }

    @Test fun typed_name_with_wrong_prefix_does_not_join() {
        val prov = FakeProvisioner()
        val vm = vm(prov = prov)
        vm.submitLabel("pw", "pop", "MyWifi")
        val s = vm.await { it is SetupStep.EnterLabel && it.error != null } as SetupStep.EnterLabel
        assertEquals("The display's network name starts with AlbumDisplay-.", s.error)
        assertTrue(s.showNameField)
        assertTrue(prov.calls.none { it.startsWith("join") || it == "scanHotspots" })
    }

    @Test fun provisioner_exception_ends_in_message_and_hotspot_left() {
        val prov = FakeProvisioner().apply { throwOnJoin = true }
        val vm = vm(prov = prov)
        vm.submitLabel("pw", "pop")
        val s = vm.await { it is SetupStep.EnterLabel && it.error != null } as SetupStep.EnterLabel
        assertEquals(SetupMessages.UNEXPECTED, s.error)
        assertTrue("leave" in prov.calls)
    }

    @Test fun scan_timeout_returns_to_label_with_virtual_time() = runTest {
        val prov = FakeProvisioner().apply { hangScan = true }
        val scope = CoroutineScope(StandardTestDispatcher(testScheduler))
        val vm = SetupViewModel(SetupMode.Full, prov, object : DisplayFinder { override fun find(timeoutMs: Long): Flow<FoundDisplay> = emptyFlow() },
            FakeStore(), FakeSignIn(SignInResult.Cancelled), { _, k -> DisplayApi(server.url("/"), k, OkHttpClient()) },
            { ZONE }, 300, 15_000, { LinkOutcome.Linked }, scope)
        vm.submitLabel("pw", "pop")
        testScheduler.runCurrent()
        assertEquals(SetupStep.JoiningHotspot, vm.step.value)
        testScheduler.advanceTimeBy(14_000); testScheduler.runCurrent()
        assertEquals(SetupStep.JoiningHotspot, vm.step.value)
        testScheduler.advanceTimeBy(2_000); testScheduler.runCurrent()
        assertEquals(SetupStep.EnterLabel(SetupMessages.NO_HOTSPOT, showNameField = true, showTypedFields = true), vm.step.value)
        assertTrue("leave" in prov.calls)
    }

    @Test fun cancel_from_busy_cleans_up() {
        val prov = FakeProvisioner().apply { hangScan = true }
        val vm = vm(prov = prov)
        vm.submitLabel("pw", "pop")
        vm.await { it == SetupStep.JoiningHotspot }
        vm.cancel()
        assertEquals(SetupStep.EnterLabel(), vm.step.value)
        assertTrue("leave" in prov.calls)
    }

    @Test fun scanJoinsNamedHotspotWithoutSearch() {
        val prov = FakeProvisioner().apply { locationOn = false }
        val vm = vm(prov = prov)
        vm.onScanned(ScanResult.Code("AD1;3F2A;pop1;hotpw1"))
        vm.await { it is SetupStep.PickWifi }
        assertEquals(listOf("join:AlbumDisplay-3F2A:hotpw1", "session:pop1"), prov.calls.take(2))
        assertTrue("scanHotspots" !in prov.calls)
    }

    @Test fun scanOfForeignCodeShowsMessage() {
        val prov = FakeProvisioner()
        val vm = vm(prov = prov)
        vm.onScanned(ScanResult.Code("hello"))
        assertEquals(SetupStep.EnterLabel(error = SetupMessages.NOT_OUR_CODE), vm.step.value)
        assertTrue(prov.calls.isEmpty())
    }

    @Test fun scanCancelledChangesNothing() {
        val vm = vm()
        vm.onScanned(ScanResult.Cancelled)
        assertEquals(SetupStep.EnterLabel(), vm.step.value)
    }

    @Test fun scannerUnavailableOpensTypedFields() {
        val vm = vm()
        vm.onScanned(ScanResult.Unavailable)
        assertEquals(SetupStep.EnterLabel(error = SetupMessages.SCANNER_UNAVAILABLE, showTypedFields = true), vm.step.value)
    }

    @Test fun typedFieldsStayOpen() {
        val vm = vm(prov = FakeProvisioner().apply { join = false })
        vm.showTypedCodes()
        assertTrue((vm.step.value as SetupStep.EnterLabel).showTypedFields)
        vm.submitLabel("pw", "pop")
        val s = vm.await { it is SetupStep.EnterLabel && it.error != null } as SetupStep.EnterLabel
        assertTrue(s.showTypedFields)
    }

    @Test fun nameFieldImpliesTypedFields() {
        val vm = vm(prov = FakeProvisioner().apply { hotspots = emptyList() })
        vm.submitLabel("pw", "pop")
        val s = vm.await { it is SetupStep.EnterLabel && it.error != null } as SetupStep.EnterLabel
        assertTrue(s.showNameField)
        assertTrue(s.showTypedFields)
    }

    @Test fun scanIgnoredWhenNotOnFirstStep() {
        val prov = FakeProvisioner()
        val vm = vm(prov = prov)
        vm.onScanned(ScanResult.Code("AD1;3F2A;pop1;hotpw1"))
        vm.await { it is SetupStep.PickWifi }
        val before = prov.calls.toList()
        vm.onScanned(ScanResult.Code("AD1;AAAA;x;y"))
        assertTrue(vm.step.value is SetupStep.PickWifi)
        assertEquals(before, prov.calls.toList())
    }

    @Test fun scanCodeToStringHidesRaw() {
        assertTrue("secret" !in ScanResult.Code("secret").toString())
    }

    @Test fun wifiOnlyStartsWithTypedFields() {
        val vm = vm(mode = SetupMode.WifiOnly)
        assertEquals(SetupStep.EnterLabel(showTypedFields = true), vm.step.value)
        vm.cancel()
        assertTrue((vm.step.value as SetupStep.EnterLabel).showTypedFields)
    }

    @Test fun fullModeStartsWithScanFirst() {
        assertEquals(SetupStep.EnterLabel(), vm().step.value)
    }

    @Test fun scanJoinRefusedUsesScanWording() {
        val vm = vm(prov = FakeProvisioner().apply { join = false })
        vm.onScanned(ScanResult.Code("AD1;3F2A;pop1;hotpw1"))
        val s = vm.await { it is SetupStep.EnterLabel && it.error != null } as SetupStep.EnterLabel
        assertEquals(SetupMessages.SCAN_JOIN_REFUSED, s.error)
        // A later typed attempt goes back to the label wording.
        vm.submitLabel("pw", "pop")
        val t = vm.await { it is SetupStep.EnterLabel && it.error == SetupMessages.JOIN_REFUSED } as SetupStep.EnterLabel
        assertEquals(SetupMessages.JOIN_REFUSED, t.error)
    }

    @Test fun scanPermissionDeniedUsesScanWording() {
        val vm = vm()
        vm.onPermissionDenied(fromScan = true)
        assertEquals(SetupMessages.SCAN_PERMISSION, (vm.step.value as SetupStep.EnterLabel).error)
    }
}
