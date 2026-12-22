package com.albumdisplay.app.phonelink

import com.albumdisplay.app.api.ApiResult
import com.albumdisplay.app.api.PhoneMessage
import com.albumdisplay.app.data.DeviceStore
import com.albumdisplay.app.data.DisplayFinder
import com.albumdisplay.app.data.FoundDisplay
import com.albumdisplay.app.data.SavedDisplay
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.Job
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.asFlow
import kotlinx.coroutines.test.StandardTestDispatcher
import kotlinx.coroutines.test.TestScope
import kotlinx.coroutines.test.advanceTimeBy
import kotlinx.coroutines.test.runCurrent
import kotlinx.coroutines.test.runTest
import okhttp3.HttpUrl
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

@OptIn(ExperimentalCoroutinesApi::class)
class PhoneLinkSenderTest {
    private val msg = PhoneMessage("playing", "Album", "Artist", "Song")
    private val jpeg = byteArrayOf(1, 2, 3)

    private class Store : DeviceStore {
        val flow = MutableStateFlow<SavedDisplay?>(SavedDisplay("AlbumDisplay-1", "old", "key"))
        val on = MutableStateFlow(true)
        val sent = MutableStateFlow<Long?>(null)
        override val saved: Flow<SavedDisplay?> = flow
        override val phoneLinkOn: Flow<Boolean> = on
        override val phoneLinkLastSentMs: Flow<Long?> = sent
        override suspend fun savePhoneLinkSent(ms: Long) { sent.value = ms }
        override suspend fun save(d: SavedDisplay) { flow.value = d }
        override suspend fun clear() { flow.value = null }
    }

    private class Finder(var result: List<FoundDisplay>) : DisplayFinder {
        var calls = 0
        override fun find(timeoutMs: Long): Flow<FoundDisplay> { calls++; return result.asFlow() }
    }

    /** A fake api per host: scripted replies, a log of calls. */
    private class FakeApi(val host: String, val log: MutableList<String>, val script: Script) :
        PhoneLinkApi {
        override suspend fun nowPlaying(m: PhoneMessage): ApiResult<Boolean> {
            log += "$host nowPlaying ${m.title}"
            script.messages += m
            return script.nowPlaying(host)
        }
        override suspend fun phoneCover(jpeg: ByteArray, album: String, artist: String): ApiResult<Unit> {
            log += "$host cover ${jpeg.size}"
            return script.cover()
        }
    }

    private class Script {
        val messages = mutableListOf<PhoneMessage>()
        var nowPlaying: (String) -> ApiResult<Boolean> = { ApiResult.Ok(false) }
        val covers = ArrayDeque<ApiResult<Unit>>()
        fun cover(): ApiResult<Unit> = covers.removeFirstOrNull() ?: ApiResult.Ok(Unit)
    }

    private class Rig(testScope: TestScope, val store: Store = Store(), val finder: Finder = Finder(emptyList())) {
        val job = Job()
        val scope = CoroutineScope(StandardTestDispatcher(testScope.testScheduler) + job)
        val log = mutableListOf<String>()
        val script = Script()
        var wifi = true
        var nowMs = 1_000_000L
        val link = WifiLink { url: HttpUrl, _: String? -> FakeApi(url.host, log, script) }
        val sender = PhoneLinkSender(
            store, finder, { if (wifi) link else null },
            clock = { nowMs }, scope = scope,
        )
    }

    /** Runs [body] with a rig whose sender lives in a scope that is cancelled afterwards. */
    private fun test(body: suspend TestScope.(Rig) -> Unit) = runTest {
        val r = Rig(this)
        try {
            body(r)
        } finally {
            r.job.cancel()
        }
    }

    @Test fun sends_when_on_and_on_wifi_and_records_the_time() = test { r ->
        r.sender.send(msg) { jpeg }
        runCurrent()
        assertEquals(listOf("old nowPlaying Song"), r.log)
        assertEquals(1_000_000L, r.store.sent.value)
    }

    @Test fun sends_nothing_while_off() = test { r ->
        r.store.on.value = false
        r.sender.send(msg) { jpeg }
        runCurrent()
        assertTrue(r.log.isEmpty())
        assertNull(r.store.sent.value)
    }

    @Test fun sends_nothing_off_wifi() = test { r ->
        r.wifi = false
        r.sender.send(msg) { jpeg }
        runCurrent()
        assertTrue(r.log.isEmpty())
    }

    @Test fun sends_nothing_without_a_saved_display() = test { r ->
        r.store.flow.value = null
        r.sender.send(msg) { jpeg }
        runCurrent()
        assertTrue(r.log.isEmpty())
    }

    @Test fun posts_the_cover_when_the_display_asks() = test { r ->
        r.script.nowPlaying = { ApiResult.Ok(true) }
        r.sender.send(msg) { jpeg }
        runCurrent()
        assertEquals(listOf("old nowPlaying Song", "old cover 3"), r.log)
    }

    @Test fun does_not_ask_for_the_cover_when_the_display_does_not_want_it() = test { r ->
        var asked = false
        r.sender.send(msg) { asked = true; jpeg }
        runCurrent()
        assertTrue(!asked)
    }

    @Test fun no_cover_available_stops_after_the_message() = test { r ->
        r.script.nowPlaying = { ApiResult.Ok(true) }
        r.sender.send(msg) { null }
        runCurrent()
        assertEquals(listOf("old nowPlaying Song"), r.log)
        assertEquals(1_000_000L, r.store.sent.value)
    }

    /** Lets [ms] pass, the tasks due at the end included. */
    private fun TestScope.pass(ms: Long) { advanceTimeBy(ms); runCurrent() }

    @Test fun a_refused_picture_is_offered_again_until_it_is_taken() = test { r ->
        r.script.nowPlaying = { ApiResult.Ok(true) }
        repeat(2) { r.script.covers += ApiResult.Refused(503, "busy") }
        r.sender.send(msg) { jpeg }
        runCurrent()
        pass(4_999)
        assertEquals(listOf("old nowPlaying Song", "old cover 3"), r.log)
        pass(1)      // 5 s: refused again
        assertEquals(4, r.log.size)
        pass(14_999)
        assertEquals(4, r.log.size)
        pass(1)      // 15 s more: taken
        assertEquals(6, r.log.size)
    }

    @Test fun a_picture_the_display_lacks_is_offered_for_as_long_as_the_song_plays() = test { r ->
        r.script.nowPlaying = { ApiResult.Ok(true) }
        repeat(100) { r.script.covers += ApiResult.Refused(503, "busy") }
        r.sender.send(msg) { jpeg }
        pass(230_000)  // 5 + 15 + 30 + 60 + 120 s
        assertEquals(12, r.log.size)
        pass(240_000)  // then every 2 min
        assertEquals(16, r.log.size)
    }

    @Test fun a_picture_is_not_offered_for_ever_while_paused() = test { r ->
        r.script.nowPlaying = { ApiResult.Ok(true) }
        repeat(100) { r.script.covers += ApiResult.Refused(503, "busy") }
        r.sender.send(msg.copy(state = "paused")) { jpeg }
        pass(3_600_000)
        assertEquals(12, r.log.size)
    }

    @Test fun a_new_album_is_confirmed_twice_then_left_alone() = test { r ->
        r.sender.send(msg) { jpeg }
        pass(14_999)
        assertEquals(1, r.log.size)
        pass(1)
        assertEquals(2, r.log.size)
        pass(45_000)
        assertEquals(3, r.log.size)
        pass(3_600_000)
        r.sender.send(msg.copy(title = "Next")) { jpeg }  // the same album: no more follow-ups
        pass(3_600_000)
        assertEquals(4, r.log.size)
    }

    @Test fun coming_back_to_an_album_confirms_it_again() = test { r ->
        r.sender.send(msg) { jpeg }
        pass(3_600_000)
        r.sender.send(msg.copy(album = "B", title = "B")) { jpeg }
        runCurrent()
        r.log.clear()
        r.sender.send(msg) { jpeg }
        pass(3_600_000)
        assertEquals(List(3) { "old nowPlaying Song" }, r.log)
    }

    @Test fun a_late_cover_never_replaces_a_message_not_yet_started() = test { r ->
        r.sender.send(msg.copy(state = "stopped")) { jpeg }
        r.sender.sendCover("Album", "Artist") { jpeg }
        runCurrent()
        assertEquals(listOf("old nowPlaying Song", "old cover 3"), r.log)
    }

    @Test fun a_no_that_becomes_send_brings_the_picture_without_a_new_song() = test { r ->
        // The display was about to ask Spotify, then was told to wait.
        r.script.nowPlaying = { ApiResult.Ok(r.script.messages.size == 2) }
        r.sender.send(msg) { jpeg }
        pass(15_000)
        assertEquals(listOf("old nowPlaying Song", "old nowPlaying Song", "old cover 3"), r.log)
    }

    @Test fun a_lost_message_is_sent_again_a_limited_number_of_times() = test { r ->
        r.script.nowPlaying = { ApiResult.Unreachable }
        r.sender.send(msg) { jpeg }
        pass(3_600_000)
        assertEquals(6, r.log.size)
        assertEquals(1, r.finder.calls)
    }

    @Test fun a_lost_stop_is_sent_again_and_not_confirmed() = test { r ->
        r.script.nowPlaying = { if (r.script.messages.size == 1) ApiResult.Unreachable else ApiResult.Ok(false) }
        r.sender.send(msg.copy(state = "stopped")) { jpeg }
        pass(3_600_000)
        assertEquals(2, r.log.size)
    }

    @Test fun a_wrong_key_is_not_tried_again() = test { r ->
        r.script.nowPlaying = { ApiResult.Unauthorized }
        r.sender.send(msg) { jpeg }
        pass(3_600_000)
        assertEquals(1, r.log.size)
    }

    @Test fun a_late_cover_that_is_refused_keeps_the_follow_up() = test { r ->
        r.script.nowPlaying = { ApiResult.Ok(true) }
        r.script.covers += ApiResult.Refused(503, "busy")
        var art: ByteArray? = null
        r.sender.send(msg) { art }
        pass(1_000)
        art = jpeg
        r.sender.sendCover("Album", "Artist") { art }
        runCurrent()
        assertEquals(listOf("old nowPlaying Song", "old cover 3"), r.log)
        pass(15_000)
        assertEquals(listOf("old nowPlaying Song", "old cover 3", "old nowPlaying Song", "old cover 3"), r.log)
    }

    @Test fun a_refused_message_is_dropped_and_not_recorded() = test { r ->
        r.script.nowPlaying = { ApiResult.Refused(503, "busy") }
        r.sender.send(msg) { jpeg }
        runCurrent()
        assertNull(r.store.sent.value)
    }

    @Test fun unreachable_looks_the_display_up_by_name_saves_the_host_and_retries() = test { r ->
        r.finder.result = listOf(FoundDisplay("Other", "9.9.9.9"), FoundDisplay("AlbumDisplay-1", "new"))
        r.script.nowPlaying = { if (it == "old") ApiResult.Unreachable else ApiResult.Ok(false) }
        r.sender.send(msg) { jpeg }
        runCurrent()
        assertEquals(listOf("old nowPlaying Song", "new nowPlaying Song"), r.log)
        assertEquals("new", r.store.flow.value!!.host)
        assertEquals(1, r.finder.calls)
        assertEquals(1_000_000L, r.store.sent.value)
    }

    @Test fun the_finder_is_asked_at_most_once_per_600_seconds() = test { r ->
        r.script.nowPlaying = { ApiResult.Unreachable }
        r.sender.send(msg) { jpeg }
        runCurrent()
        assertEquals(1, r.finder.calls)
        // 599 999 ms later: dropped without a look-up or a retry.
        r.nowMs += 599_999
        r.log.clear()
        r.sender.send(msg.copy(title = "Two")) { jpeg }
        runCurrent()
        assertEquals(1, r.finder.calls)
        assertEquals(listOf("old nowPlaying Two"), r.log)
        // 600 000 ms after the first look-up: asks again.
        r.nowMs += 1
        r.sender.send(msg.copy(title = "Three")) { jpeg }
        runCurrent()
        assertEquals(2, r.finder.calls)
    }

    @Test fun a_display_that_cannot_be_found_drops_the_message() = test { r ->
        r.script.nowPlaying = { ApiResult.Unreachable }
        r.sender.send(msg) { jpeg }
        runCurrent()
        assertEquals(listOf("old nowPlaying Song"), r.log)
        assertNull(r.store.sent.value)
    }

    @Test fun the_newest_message_replaces_one_not_yet_started() = test { r ->
        r.sender.send(msg.copy(title = "A")) { jpeg }
        r.sender.send(msg.copy(title = "B")) { jpeg }
        r.sender.send(msg.copy(title = "C")) { jpeg }
        runCurrent()
        assertEquals(listOf("old nowPlaying C"), r.log)
    }

    @Test fun a_newer_message_replaces_the_follow_up_at_once() = test { r ->
        r.script.nowPlaying = { ApiResult.Ok(true) }
        r.script.covers += ApiResult.Refused(503, "busy")
        r.sender.send(msg.copy(title = "A")) { jpeg }
        pass(1_000) // A's follow-up is due in 4 s
        r.sender.send(msg.copy(title = "B")) { jpeg }
        runCurrent()
        assertEquals(listOf("old nowPlaying A", "old cover 3", "old nowPlaying B", "old cover 3"), r.log)
        pass(10_000) // and A's never comes
        assertEquals(4, r.log.size)
    }

    @Test fun the_503_retry_is_dropped_when_the_switch_goes_off_meanwhile() = test { r ->
        r.script.nowPlaying = { ApiResult.Ok(true) }
        r.script.covers += ApiResult.Refused(503, "busy")
        r.sender.send(msg) { jpeg }
        pass(1_000)
        r.store.on.value = false
        pass(60_000)
        assertEquals(listOf("old nowPlaying Song", "old cover 3"), r.log)
    }

    @Test fun the_503_retry_is_dropped_when_wifi_goes_meanwhile() = test { r ->
        r.script.nowPlaying = { ApiResult.Ok(true) }
        r.script.covers += ApiResult.Refused(503, "busy")
        r.sender.send(msg) { jpeg }
        pass(1_000)
        r.wifi = false
        pass(60_000)
        assertEquals(listOf("old nowPlaying Song", "old cover 3"), r.log)
    }

    @Test fun running_out_of_memory_on_the_cover_drops_it_and_keeps_sending() = test { r ->
        r.script.nowPlaying = { ApiResult.Ok(true) }
        r.sender.send(msg.copy(title = "A")) { throw OutOfMemoryError("big") }
        runCurrent()
        r.sender.send(msg.copy(title = "B")) { jpeg }
        runCurrent()
        assertEquals(listOf("old nowPlaying A", "old nowPlaying B", "old cover 3"), r.log)
    }

    @Test fun a_long_title_is_cut_to_200_characters_album_and_artist_are_not() = test { r ->
        val long = "x".repeat(150)
        r.sender.send(PhoneMessage("playing", long + long, long, "t".repeat(199) + "\uD83C\uDFB5" + "tail")) { jpeg }
        runCurrent()
        val sent = r.script.messages.single()
        assertEquals("t".repeat(199) + "\uD83C\uDFB5", sent.title) // 200 characters; the emoji is not split
        assertEquals(300, sent.album.length)
        assertEquals(150, sent.artist.length)
    }

    @Test fun a_short_title_is_sent_as_it_is() {
        assertEquals("Song", clipTitle("Song"))
        assertEquals(200, clipTitle("y".repeat(201)).length)
        assertEquals("y".repeat(200), clipTitle("y".repeat(200)))
    }

    @Test fun switching_off_after_a_message_says_gone_once_with_its_fields() = test { r ->
        r.sender.switchedOn()
        r.sender.send(msg) { jpeg }
        runCurrent()
        r.store.on.value = false
        r.sender.switchedOff(msg)
        runCurrent()
        assertEquals(listOf("old nowPlaying Song", "old nowPlaying Song"), r.log)
        assertEquals(PhoneMessage("gone", "Album", "Artist", "Song"), r.script.messages.last())
        // A second switch-off with nothing sent since: nothing.
        r.sender.switchedOff(msg)
        runCurrent()
        assertEquals(2, r.log.size)
    }

    @Test fun switching_off_with_nothing_sent_since_switching_on_sends_nothing() = test { r ->
        r.sender.send(msg) { jpeg }
        runCurrent()
        r.sender.switchedOn() // off and on again: the earlier message does not count
        r.store.on.value = false
        r.sender.switchedOff(msg)
        runCurrent()
        assertEquals(listOf("old nowPlaying Song"), r.log)
    }

    @Test fun switching_off_after_a_message_the_display_did_not_take_sends_nothing() = test { r ->
        r.script.nowPlaying = { ApiResult.Refused(503, "busy") }
        r.sender.send(msg) { jpeg }
        runCurrent()
        r.store.on.value = false
        r.sender.switchedOff(msg)
        runCurrent()
        assertEquals(listOf("old nowPlaying Song"), r.log)
    }

    @Test fun the_gone_of_switching_off_needs_wifi() = test { r ->
        r.sender.send(msg) { jpeg }
        runCurrent()
        r.store.on.value = false
        r.wifi = false
        r.sender.switchedOff(msg)
        runCurrent()
        assertEquals(listOf("old nowPlaying Song"), r.log)
    }

    @Test fun a_late_cover_is_posted_alone() = test { r ->
        r.sender.sendCover("Album", "Artist") { jpeg }
        runCurrent()
        assertEquals(listOf("old cover 3"), r.log)
    }

    @Test fun a_late_cover_is_not_posted_while_off_or_off_wifi() = test { r ->
        r.store.on.value = false
        r.sender.sendCover("Album", "Artist") { jpeg }
        runCurrent()
        r.store.on.value = true
        r.wifi = false
        r.sender.sendCover("Album", "Artist") { jpeg }
        runCurrent()
        assertTrue(r.log.isEmpty())
    }

    @Test fun a_failure_inside_one_send_does_not_stop_the_next() = test { r ->
        r.script.nowPlaying = { if (r.log.size < 2) throw IllegalStateException("boom") else ApiResult.Ok(false) }
        r.sender.send(msg.copy(title = "A")) { jpeg }
        runCurrent()
        r.sender.send(msg.copy(title = "B")) { jpeg }
        runCurrent()
        assertEquals(listOf("old nowPlaying A", "old nowPlaying B"), r.log)
    }

    @Test fun timeLeftIsWorkedOutWhenSent() = test { r ->
        r.sender.send(msg, endsAtMs = r.nowMs + 60_000) { jpeg }
        runCurrent()
        assertEquals(60_000L, r.script.messages.single().leftMs)
    }

    @Test fun aLateSendCountsTheTimeThatPassed() = test { r ->
        r.wifi = false  // off Wi-Fi first; the follow-up goes out 5 s later
        r.sender.send(msg, endsAtMs = r.nowMs + 60_000) { jpeg }
        runCurrent()
        r.wifi = true
        r.nowMs += 90_000
        pass(5_000)
        assertEquals(0L, r.script.messages.single().leftMs)
    }

    @Test fun aFollowUpRepeatsTheMessageWithAFreshTimeLeft() = test { r ->
        r.sender.send(msg.copy(remote = true), endsAtMs = r.nowMs + 100_000) { jpeg }
        runCurrent()
        r.nowMs += 15_000
        pass(15_000)
        assertEquals(listOf(100_000L, 85_000L), r.script.messages.map { it.leftMs })
        assertEquals(listOf(true, true), r.script.messages.map { it.remote })
    }

    @Test fun pausedCarriesNoTimeLeft() = test { r ->
        r.sender.send(msg.copy(state = "paused"), endsAtMs = r.nowMs + 60_000) { jpeg }
        runCurrent()
        assertNull(r.script.messages.single().leftMs)
    }

    @Test fun noEndMeansNoTimeLeft() = test { r ->
        r.sender.send(msg) { jpeg }
        runCurrent()
        assertNull(r.script.messages.single().leftMs)
    }
}
