package com.albumdisplay.app.phonelink

import com.albumdisplay.app.api.ApiResult
import com.albumdisplay.app.api.DisplayApi
import com.albumdisplay.app.api.PhoneMessage
import com.albumdisplay.app.data.DeviceStore
import com.albumdisplay.app.data.DisplayFinder
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.firstOrNull
import kotlinx.coroutines.launch
import kotlinx.coroutines.withTimeoutOrNull
import java.util.concurrent.atomic.AtomicLong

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
 * link is off, except the one "gone" of [switchedOff]. A failed send is dropped (the next change sends again).
 * A message's cover runs only when the display asks for the picture.
 */
class PhoneLinkSender(
    private val store: DeviceStore,
    private val finder: DisplayFinder,
    private val wifi: () -> WifiLink?,
    private val clock: () -> Long,
    private val pause: suspend (Long) -> Unit = { delay(it) },
    scope: CoroutineScope,
) {
    private sealed interface Item { val seq: Long }
    private class Message(override val seq: Long, val message: PhoneMessage, val cover: () -> ByteArray?) : Item
    private class CoverOnly(
        override val seq: Long, val album: String, val artist: String, val cover: () -> ByteArray?,
    ) : Item
    private class Gone(override val seq: Long, val message: PhoneMessage) : Item

    private val pending = Channel<Item>(Channel.CONFLATED)
    private val queued = AtomicLong()  // seq of the newest item handed in
    private var lastLookupMs: Long? = null
    @Volatile private var sentSinceOn = false  // the display took a message since the switch went on

    init {
        scope.launch {
            for (p in pending) {
                try {
                    process(p)
                } catch (e: CancellationException) {
                    throw e
                } catch (e: Exception) {
                    // Dropped; the next change sends again.
                } catch (e: OutOfMemoryError) {
                    // Same: the phone link never takes the app down.
                }
            }
        }
    }

    fun send(m: PhoneMessage, cover: () -> ByteArray?) = enqueue { Message(it, m, cover) }

    /** The picture for [album] / [artist] alone, for a display that asked before the phone had it ([LateCover]). */
    fun sendCover(album: String, artist: String, cover: () -> ByteArray?) = enqueue { CoverOnly(it, album, artist, cover) }

    /** The switch went on: from now on, switching off says "gone" only if a message has been taken since. */
    fun switchedOn() {
        sentSinceOn = false
    }

    /**
     * The switch went off: one "gone" with [last]'s fields, so the display returns to its own schedule at once,
     * but only if the display took a message since the switch went on. Sent although the switch is off.
     */
    fun switchedOff(last: PhoneMessage) = enqueue { Gone(it, last.copy(state = "gone")) }

    private fun enqueue(make: (Long) -> Item) {
        pending.trySend(make(queued.incrementAndGet()))
    }

    private suspend fun process(p: Item) {
        when (p) {
            is Message -> if (store.phoneLinkOn.first()) message(p.seq, p.message, p.cover)
            is Gone -> {
                val sent = sentSinceOn
                sentSinceOn = false
                if (sent) message(p.seq, p.message, null)
            }
            is CoverOnly -> {
                if (!store.phoneLinkOn.first()) return
                val link = wifi() ?: return
                val saved = store.saved.first() ?: return
                postCover(link.api(DisplayApi.baseUrl(saved.host), saved.deviceKey), p.seq, p.album, p.artist, p.cover)
            }
        }
    }

    private suspend fun message(seq: Long, m: PhoneMessage, cover: (() -> ByteArray?)?) {
        val link = wifi() ?: return
        val saved = store.saved.first() ?: return
        val msg = m.copy(title = clipTitle(m.title))
        var api = link.api(DisplayApi.baseUrl(saved.host), saved.deviceKey)
        var reply = api.nowPlaying(msg)
        if (reply is ApiResult.Unreachable) {
            val host = lookUp(saved.name) ?: return
            if (host != saved.host) store.save(saved.copy(host = host))
            api = link.api(DisplayApi.baseUrl(host), saved.deviceKey)
            reply = api.nowPlaying(msg)
        }
        if (reply !is ApiResult.Ok) return
        store.savePhoneLinkSent(clock())
        if (cover == null) return  // the "gone" of switching off
        sentSinceOn = true
        if (reply.value) postCover(api, seq, msg.album, msg.artist, cover)
    }

    /** A 503 is tried once more after [RETRY_MS], only if the switch is still on, Wi-Fi is still there and nothing newer waits. */
    private suspend fun postCover(api: PhoneLinkApi, seq: Long, album: String, artist: String, cover: () -> ByteArray?) {
        val jpeg = try {
            cover()
        } catch (e: OutOfMemoryError) {
            null
        } ?: return
        val posted = api.phoneCover(jpeg, album, artist)
        if (posted is ApiResult.Refused && posted.code == 503) {
            pause(RETRY_MS)
            if (!store.phoneLinkOn.first() || wifi() == null || queued.get() != seq) return
            api.phoneCover(jpeg, album, artist)
        }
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
        const val RETRY_MS = 5000L
        const val LOOKUP_GAP_MS = 600_000L
        const val DISCOVERY_MS = 10_000L
    }
}
