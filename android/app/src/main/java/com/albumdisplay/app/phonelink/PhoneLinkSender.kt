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
import okhttp3.HttpUrl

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
 * Posts phone messages to the saved display, one at a time. No queue: [send] keeps only the newest message that has
 * not started yet. Sends nothing while the phone link is off or the phone is not on Wi-Fi. A failed send is
 * dropped (the next change sends again). [cover] runs only when the display asks for the picture.
 */
class PhoneLinkSender(
    private val store: DeviceStore,
    private val finder: DisplayFinder,
    private val apiFactory: (HttpUrl, String?) -> PhoneLinkApi,
    private val wifiOnly: () -> Boolean,
    private val clock: () -> Long,
    private val pause: suspend (Long) -> Unit = { delay(it) },
    scope: CoroutineScope,
) {
    private class Pending(val message: PhoneMessage, val cover: () -> ByteArray?)

    private val pending = Channel<Pending>(Channel.CONFLATED)
    private var lastLookupMs: Long? = null

    init {
        scope.launch {
            for (p in pending) {
                try {
                    process(p)
                } catch (e: CancellationException) {
                    throw e
                } catch (e: Exception) {
                    // Dropped; the next change sends again.
                }
            }
        }
    }

    fun send(m: PhoneMessage, cover: () -> ByteArray?) {
        pending.trySend(Pending(m, cover))
    }

    private suspend fun process(p: Pending) {
        if (!store.phoneLinkOn.first() || !wifiOnly()) return
        val saved = store.saved.first() ?: return
        var api = apiFactory(DisplayApi.baseUrl(saved.host), saved.deviceKey)
        var reply = api.nowPlaying(p.message)
        if (reply is ApiResult.Unreachable) {
            val host = lookUp(saved.name) ?: return
            if (host != saved.host) store.save(saved.copy(host = host))
            api = apiFactory(DisplayApi.baseUrl(host), saved.deviceKey)
            reply = api.nowPlaying(p.message)
        }
        if (reply !is ApiResult.Ok) return
        store.savePhoneLinkSent(clock())
        if (!reply.value) return

        val jpeg = p.cover() ?: return
        val posted = api.phoneCover(jpeg, p.message.album, p.message.artist)
        if (posted is ApiResult.Refused && posted.code == 503) {
            pause(RETRY_MS)
            api.phoneCover(jpeg, p.message.album, p.message.artist)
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
