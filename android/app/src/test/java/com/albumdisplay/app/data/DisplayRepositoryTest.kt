package com.albumdisplay.app.data

import com.albumdisplay.app.api.DisplayApi
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.flowOf
import kotlinx.coroutines.test.runTest
import okhttp3.OkHttpClient
import okhttp3.mockwebserver.MockResponse
import okhttp3.mockwebserver.MockWebServer
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test

class DisplayRepositoryTest {
    private lateinit var live: MockWebServer
    private val infoJson = """{"name":"AlbumDisplay-3F2A","firmware":"0.1.0","api":1,"setUp":true}"""

    private class FakeStore(initial: SavedDisplay?) : DeviceStore {
        val flow = MutableStateFlow(initial)
        override val saved: Flow<SavedDisplay?> = flow
        override suspend fun save(d: SavedDisplay) { flow.value = d }
        override suspend fun clear() { flow.value = null }
    }

    private class FakeFinder(val found: List<FoundDisplay>) : DisplayFinder {
        var calls = 0
        var timeoutMs = -1L
        override fun find(timeoutMs: Long): Flow<FoundDisplay> { calls++; this.timeoutMs = timeoutMs; return kotlinx.coroutines.flow.flow { found.forEach { emit(it) } } }
    }

    @Before fun setUp() { live = MockWebServer(); live.start() }
    @After fun tearDown() { runCatching { live.shutdown() } }

    private val factory: (okhttp3.HttpUrl, String?) -> DisplayApi = { url, key -> DisplayApi(url, key, OkHttpClient()) }

    private fun deadHost(): String {
        val s = MockWebServer(); s.start(); val h = "${s.hostName}:${s.port}"; s.shutdown(); return h
    }

    @Test fun ipChangeIsRediscovered() = runTest {
        live.enqueue(MockResponse().setBody(infoJson))
        val liveHost = "${live.hostName}:${live.port}"
        val store = FakeStore(SavedDisplay("AlbumDisplay-3F2A", deadHost(), "k"))
        val finder = FakeFinder(listOf(FoundDisplay("AlbumDisplay-OTHER", "10.9.9.9"), FoundDisplay("AlbumDisplay-3F2A", liveHost)))
        val repo = DisplayRepository(store, finder, factory)
        val api = repo.api()!!
        assertEquals(liveHost, store.flow.value!!.host)
        assertEquals("k", store.flow.value!!.deviceKey)
        assertTrue(api.info() is com.albumdisplay.app.api.ApiResult.Ok)
        assertEquals(1, finder.calls)
    }

    @Test fun reachableSavedHostDoesNotRediscover() = runTest {
        live.enqueue(MockResponse().setBody(infoJson))
        val host = "${live.hostName}:${live.port}"
        val finder = FakeFinder(emptyList())
        val repo = DisplayRepository(FakeStore(SavedDisplay("AlbumDisplay-3F2A", host, "k")), finder, factory)
        assertTrue(repo.api() != null)
        assertEquals(0, finder.calls)
    }

    @Test fun notFoundKeepsSavedHost() = runTest {
        val dead = deadHost()
        val store = FakeStore(SavedDisplay("AlbumDisplay-3F2A", dead, "k"))
        val repo = DisplayRepository(store, FakeFinder(listOf(FoundDisplay("Other", "1.2.3.4"))), factory)
        assertTrue(repo.api() != null)
        assertEquals(dead, store.flow.value!!.host)
    }

    @Test fun noSavedDisplayGivesNull() = runTest {
        val repo = DisplayRepository(FakeStore(null), FakeFinder(emptyList()), factory)
        assertNull(repo.api())
    }

    // The saved address answers, but too late: the look-up moves on to the name search instead of waiting.
    @Test fun slowSavedHostFallsThroughToTheSearch() = runTest {
        live.enqueue(MockResponse().setBody(infoJson).setHeadersDelay(1500, java.util.concurrent.TimeUnit.MILLISECONDS))
        val host = "${live.hostName}:${live.port}"
        val store = FakeStore(SavedDisplay("AlbumDisplay-3F2A", host, "k"))
        val finder = FakeFinder(emptyList())
        val quick: (okhttp3.HttpUrl, String?) -> DisplayApi = { url, key -> DisplayApi(url, key, OkHttpClient(), reachCheckMs = 300) }
        val api = DisplayRepository(store, finder, quick).api()
        assertTrue(api != null)
        assertEquals(1, finder.calls)
        assertEquals(host, store.flow.value!!.host) // not found by name: the saved address is kept
    }

    @Test fun lostDisplayIsSearchedFor10s() = runTest {
        val finder = FakeFinder(emptyList())
        DisplayRepository(FakeStore(SavedDisplay("AlbumDisplay-3F2A", deadHost(), "k")), finder, factory).api()
        assertEquals(1, finder.calls)
        assertEquals(10000L, finder.timeoutMs)
    }
}
