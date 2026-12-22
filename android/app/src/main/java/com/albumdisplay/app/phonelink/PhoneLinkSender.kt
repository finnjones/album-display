package com.albumdisplay.app.phonelink

import com.albumdisplay.app.api.ApiResult
import com.albumdisplay.app.api.DisplayApi
import com.albumdisplay.app.api.PhoneMessage
import com.albumdisplay.app.data.DeviceStore
import com.albumdisplay.app.data.DisplayFinder
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.firstOrNull
import kotlinx.coroutines.launch
import kotlinx.coroutines.selects.onTimeout
import kotlinx.coroutines.selects.select
import kotlinx.coroutines.withTimeoutOrNull

/** The display's limit on a message is 2,048 bytes; album and artist are sent as they are, the title is cut to this. */
const val TITLE_MAX_CHARS = 200

/** [title] cut to [TITLE_MAX_CHARS] characters (code points: a character outside the BMP is never split). */
fun clipTitle(title: String): String =
    if (title.codePointCount(0, title.length) <= TITLE_MAX_CHARS) title
    else title.substring(0, title.offsetByCodePoints(0, TITLE_MAX_CHARS))

/** The two display calls the phone link makes. [DisplayApi] is adapted to it in [AppGraph][com.albumdisplay.app.AppGraph]. */
interface PhoneLinkApi {
    suspend fun nowPlaying(m: PhoneMessage): ApiResult<Boolean>
    suspend fun phoneCover(jpeg: ByteArray, album: String, artist: String): ApiResult<Unit>
}

fun DisplayApi.asPhoneLinkApi(): PhoneLinkApi = object : PhoneLinkApi {
    override suspend fun nowPlaying(m: PhoneMessage) = this@asPhoneLinkApi.nowPlaying(m)
    override suspend fun phoneCover(jpeg: ByteArray, album: String, artist: String) =
        this@asPhoneLinkApi.phoneCover(jpeg, album, artist)
}

/**
 * Posts phone messages to the saved display, one at a time, over the phone's Wi-Fi ([wifi]; null: no Wi-Fi, nothing
 * is sent). No queue: the newest item that has not started yet replaces an older one. Sends nothing while the phone
 * link is off, except the one "gone" of [switchedOff]. A message's cover runs only when the display asks for the
 * picture.
 *
 * The newest message is followed up by sending it again, so a cover that got lost is asked for again without waiting
 * for the next song. Anything newer replaces the follow-up at once.
 * - It failed (no Wi-Fi, no answer, the picture refused or not there yet): after [FAILED_MS]. A picture the display
 *   still lacks while the song plays goes on at the last step; everything else ends there.
 * - It went through for a new album: after [CONFIRM_MS]. The display may have answered "no" because its panel was off,
 *   and a picture it took may still have failed to show. Songs of an album that went through need no follow-up.
 */
@OptIn(ExperimentalCoroutinesApi::class)
class PhoneLinkSender(
    private val store: DeviceStore,
    private val finder: DisplayFinder,
    private val wifi: () -> WifiLink?,
    private val clock: () -> Long,
    scope: CoroutineScope,
) {
    private sealed interface Item
    private class Message(
        val message: PhoneMessage, val cover: () -> ByteArray?, val failures: Int = 0, val confirms: Int = 0,
        val endsAtMs: Long? = null,
    ) : Item {
        val key = message.album + "\n" + message.artist
    }
    private class CoverOnly(val album: String, val artist: String, val cover: () -> ByteArray?) : Item
    private class Gone(val message: PhoneMessage) : Item

    /** Send [item] again [afterMs] from now, unless something newer comes first. */
    private class FollowUp(val afterMs: Long, val item: Message)

    private enum class Outcome { Dropped, MessageFailed, PictureFailed, Through }

    private val pending = Channel<Item>(Channel.CONFLATED)
    private val lateCovers = Channel<CoverOnly>(Channel.CONFLATED)  // apart, so a cover never replaces a message
    @Volatile private var throughKey: String? = null  // the album whose message went through and was confirmed
    private var lastLookupMs: Long? = null
    @Volatile private var sentSinceOn = false  // the display took a message since the switch went on

    init {
        scope.launch {
            var next: FollowUp? = null
            while (true) {
                val waiting = next
                val item = select<Item> {
                    pending.onReceive { it }
                    lateCovers.onReceive { it }
                    if (waiting != null) onTimeout(waiting.afterMs) { waiting.item }
                }
                next = try {
                    process(item, waiting)
                } catch (e: CancellationException) {
                    throw e
                } catch (e: Exception) {
                    null  // Dropped; the next change sends again.
                } catch (e: OutOfMemoryError) {
                    null  // Same: the phone link never takes the app down.
                }
            }
        }
    }

    /** [endsAtMs]: when the song ends, on this sender's clock; each send (follow-ups too) works out the time left. */
    fun send(m: PhoneMessage, endsAtMs: Long? = null, cover: () -> ByteArray?) = enqueue(Message(m, cover, endsAtMs = endsAtMs))

    /** The picture for [album] / [artist] alone, for a display that asked before the phone had it ([LateCover]). */
    fun sendCover(album: String, artist: String, cover: () -> ByteArray?) {
        lateCovers.trySend(CoverOnly(album, artist, cover))
    }

    /** The switch went on: from now on, switching off says "gone" only if a message has been taken since. */
    fun switchedOn() {
        sentSinceOn = false
        throughKey = null
    }

    /**
     * The switch went off: one "gone" with [last]'s fields, so the display returns to its own schedule at once,
     * but only if the display took a message since the switch went on. Sent although the switch is off.
     */
    fun switchedOff(last: PhoneMessage) = enqueue(Gone(last.copy(state = "gone")))

    private fun enqueue(item: Item) {
        pending.trySend(item)
    }

    /** Sends [p]; returns what to send again and when. [waiting]: the follow-up that was due when [p] came. */
    private suspend fun process(p: Item, waiting: FollowUp?): FollowUp? = when (p) {
        is Message ->
            if (store.phoneLinkOn.first()) followUp(p, message(p.message, p.cover, p.endsAtMs)) else null
        is Gone -> {
            val sent = sentSinceOn
            sentSinceOn = false
            throughKey = null
            if (sent) message(p.message, null, null)
            null
        }
        is CoverOnly -> {
            val link = wifi()
            val saved = store.saved.first()
            if (!store.phoneLinkOn.first() || link == null || saved == null) {
                waiting
            } else {
                val api = link.api(DisplayApi.baseUrl(saved.host), saved.deviceKey)
                val outcome = postCover(api, p.album, p.artist, p.cover)
                val m = waiting?.item
                if (m != null && m.message.album == p.album && m.message.artist == p.artist) followUp(m, outcome)
                else waiting
            }
        }
    }

    private fun followUp(m: Message, outcome: Outcome): FollowUp? {
        val playing = m.message.state == "playing"
        if (m.key != throughKey) throughKey = null
        return when (outcome) {
            Outcome.Dropped -> null
            Outcome.MessageFailed, Outcome.PictureFailed -> {
                throughKey = null
                val goesOn = outcome == Outcome.PictureFailed && playing
                if (m.failures >= FAILED_MS.size && !goesOn) null
                else FollowUp(
                    FAILED_MS[minOf(m.failures, FAILED_MS.size - 1)],
                    Message(m.message, m.cover, m.failures + 1, m.confirms, m.endsAtMs),
                )
            }
            Outcome.Through -> when {
                !playing && m.message.state != "paused" -> {
                    throughKey = null
                    null
                }
                m.key == throughKey -> null
                m.confirms >= CONFIRM_MS.size -> {
                    throughKey = m.key
                    null
                }
                else -> FollowUp(CONFIRM_MS[m.confirms], Message(m.message, m.cover, m.failures, m.confirms + 1, m.endsAtMs))
            }
        }
    }

    private suspend fun message(m: PhoneMessage, cover: (() -> ByteArray?)?, endsAtMs: Long?): Outcome {
        val saved = store.saved.first() ?: return Outcome.Dropped
        val link = wifi() ?: return Outcome.MessageFailed
        val left = if (m.state == "playing") endsAtMs?.let { (it - clock()).coerceAtLeast(0) } else null
        val msg = m.copy(title = clipTitle(m.title), leftMs = left)
        var api = link.api(DisplayApi.baseUrl(saved.host), saved.deviceKey)
        var reply = api.nowPlaying(msg)
        if (reply is ApiResult.Unreachable) {
            val host = lookUp(saved.name) ?: return Outcome.MessageFailed
            if (host != saved.host) store.save(saved.copy(host = host))
            api = link.api(DisplayApi.baseUrl(host), saved.deviceKey)
            reply = api.nowPlaying(msg)
        }
        if (reply is ApiResult.Unauthorized || reply is ApiResult.BadRequest) return Outcome.Dropped
        if (reply !is ApiResult.Ok) return Outcome.MessageFailed
        store.savePhoneLinkSent(clock())
        if (cover == null) return Outcome.Through  // the "gone" of switching off
        sentSinceOn = true
        return if (reply.value) postCover(api, msg.album, msg.artist, cover) else Outcome.Through
    }

    private suspend fun postCover(api: PhoneLinkApi, album: String, artist: String, cover: () -> ByteArray?): Outcome {
        val jpeg = try {
            cover()
        } catch (e: OutOfMemoryError) {
            null
        } ?: return Outcome.PictureFailed
        return if (api.phoneCover(jpeg, album, artist) is ApiResult.Ok) Outcome.Through else Outcome.PictureFailed
    }

    /** The display's new host by its saved name, or null; at most once per [LOOKUP_GAP_MS], like a failed look-up. */
    private suspend fun lookUp(name: String): String? {
        val now = clock()
        val last = lastLookupMs
        if (last != null && now - last < LOOKUP_GAP_MS) return null
        lastLookupMs = now
        return withTimeoutOrNull(DISCOVERY_MS + 1000) {
            finder.find(DISCOVERY_MS).firstOrNull { it.name == name }
        }?.host
    }

    private companion object {
        val FAILED_MS = longArrayOf(5_000, 15_000, 30_000, 60_000, 120_000)
        val CONFIRM_MS = longArrayOf(15_000, 45_000)
        const val LOOKUP_GAP_MS = 600_000L
        const val DISCOVERY_MS = 10_000L
    }
}
