package com.albumdisplay.app.data

import com.albumdisplay.app.BuildConfig
import com.albumdisplay.app.api.ApiResult
import com.albumdisplay.app.api.Cover
import com.albumdisplay.app.api.DisplayApi
import com.albumdisplay.app.api.DisplayState
import com.albumdisplay.app.api.PowerState
import com.albumdisplay.app.spotify.SignInResult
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

class LinkDisplayTest {
    private lateinit var server: MockWebServer
    @Before fun setUp() { server = MockWebServer(); server.start() }
    @After fun tearDown() { runCatching { server.shutdown() } }

    private fun api() = DisplayApi(DisplayApi.baseUrl("${server.hostName}:${server.port}"), "k", OkHttpClient())

    private fun st(spotify: String, err: String = "") = ApiResult.Ok(
        DisplayState(PowerState(true, "schedule", 0, null), 60, null as Cover?, spotify, true, err),
    )

    @Test fun cancelled_signin_sends_nothing() = runTest {
        assertNull(linkDisplay(api(), SignInResult.Cancelled))
        assertNull(linkDisplay(api(), SignInResult.Failed("boom")))
        assertEquals(0, server.requestCount)
    }

    @Test fun ok_signin_posts_client_and_token() = runTest {
        server.enqueue(MockResponse().setResponseCode(204))
        val r = linkDisplay(api(), SignInResult.Ok("R"))
        assertTrue(r is ApiResult.Ok)
        val req = server.takeRequest()
        assertEquals("POST", req.method)
        assertEquals("/spotify", req.path)
        assertEquals("""{"clientId":"${BuildConfig.SPOTIFY_CLIENT_ID}","refreshToken":"R"}""", req.body.readUtf8())
    }

    @Test fun failedPostIsReportedNotRetried() = runTest {
        server.enqueue(MockResponse().setResponseCode(500))
        val r = linkDisplay(api(), SignInResult.Ok("R"))
        assertEquals(ApiResult.UnexpectedStatus(500), r)
        assertEquals(1, server.requestCount)
    }

    @Test fun awaitLinked_linkedAfterTwoPolls() = runTest {
        val seq = listOf(st("not_linked"), st("not_linked"), st("linked")).iterator()
        var polls = 0
        val r = awaitLinked({ polls++; seq.next() }, 15000)
        assertEquals(LinkOutcome.Linked, r)
        assertEquals(3, polls)
    }

    @Test fun awaitLinked_saveFailed() = runTest {
        val r = awaitLinked({ st("not_linked", "spotify_link_save_failed") }, 15000)
        assertEquals(LinkOutcome.SaveFailed, r)
    }

    @Test fun awaitLinked_needsRelink() = runTest {
        assertEquals(LinkOutcome.NeedsRelink, awaitLinked({ st("needs_relink") }, 15000))
    }

    @Test fun awaitLinked_timesOut() = runTest {
        var polls = 0
        val r = awaitLinked({ polls++; st("not_linked") }, 5000)
        assertEquals(LinkOutcome.Timeout, r)
        assertTrue(polls in 5..7)
    }

    @Test fun awaitLinked_survivesTransientUnreachable() = runTest {
        val seq = listOf<ApiResult<DisplayState>>(ApiResult.Unreachable, st("linked")).iterator()
        assertEquals(LinkOutcome.Linked, awaitLinked({ seq.next() }, 15000))
    }

    @Test fun awaitLinked_viaApi() = runTest {
        server.enqueue(MockResponse().setBody("""{"power":{"on":true,"reason":"schedule","manualOnRemainingS":0,"nextChange":null},"brightness":60,"cover":null,"spotify":"linked","clockSynced":true,"lastError":""}"""))
        assertEquals(LinkOutcome.Linked, awaitLinked(api(), 15000))
    }

    @Test fun awaitLinked_staleNeedsRelinkThenLinked() = runTest {
        val seq = listOf(st("needs_relink"), st("needs_relink"), st("linked")).iterator()
        assertEquals(LinkOutcome.Linked, awaitLinked({ seq.next() }, 15000))
    }

    @Test fun awaitLinked_stateChangeToSaveFailedCountsImmediately() = runTest {
        val seq = listOf(st("not_linked"), st("not_linked", "spotify_link_save_failed")).iterator()
        var polls = 0
        assertEquals(LinkOutcome.SaveFailed, awaitLinked({ polls++; seq.next() }, 15000))
        assertEquals(2, polls)
    }

    @Test fun awaitLinked_saveFailedAfterGraceCounts() = runTest {
        var polls = 0
        val r = awaitLinked({ polls++; st("not_linked", "spotify_link_save_failed") }, 15000)
        assertEquals(LinkOutcome.SaveFailed, r)
        assertEquals(6, polls)
    }
}
