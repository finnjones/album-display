package com.albumdisplay.app.api

import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.currentCoroutineContext
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.suspendCancellableCoroutine
import kotlinx.coroutines.withContext
import kotlinx.serialization.Serializable
import kotlinx.serialization.encodeToString
import okhttp3.Call
import okhttp3.Callback
import okhttp3.HttpUrl
import okhttp3.HttpUrl.Companion.toHttpUrl
import okhttp3.MediaType.Companion.toMediaType
import okhttp3.OkHttpClient
import okhttp3.Request
import okhttp3.RequestBody
import okhttp3.RequestBody.Companion.toRequestBody
import okhttp3.Response
import okio.BufferedSink
import java.io.File
import java.io.IOException
import java.net.URLEncoder
import java.util.concurrent.TimeUnit
import kotlin.coroutines.resume

sealed interface ApiResult<out T> {
    data class Ok<T>(val value: T) : ApiResult<T>
    data object Unauthorized : ApiResult<Nothing>
    data class BadRequest(val reason: String) : ApiResult<Nothing>
    /** The display refused with a JSON `{"error":reason}` body (e.g. 409 busy, 422 bad_signature). */
    data class Refused(val code: Int, val reason: String) : ApiResult<Nothing>
    /** Any status the endpoint does not define (5xx, a wrong 2xx, stray 404). */
    data class UnexpectedStatus(val code: Int) : ApiResult<Nothing>
    /** Right status but the body did not parse or had the wrong size. */
    data object Malformed : ApiResult<Nothing>
    /** Network failure or timeout. */
    data object Unreachable : ApiResult<Nothing>
}

@Serializable private data class PowerBody(val mode: String)
@Serializable private data class SpotifyBody(val clientId: String, val refreshToken: String)
@Serializable private data class NowPlayingReply(val cover: String = "")
@Serializable private data class ErrorBody(val error: String = "")

/**
 * Every request except the firmware upload is cancellable: cancelling the calling coroutine cancels the
 * request at once, and it surfaces as that cancellation, never as [ApiResult.Unreachable], and is never re-sent.
 */
class DisplayApi(
    private val baseUrl: HttpUrl,
    private val deviceKey: String?,
    client: OkHttpClient,
    /** Whole-call limit of [reachCheck]. */
    reachCheckMs: Long = REACH_CHECK_MS,
) {
    private val http: OkHttpClient = client.newBuilder()
        .connectTimeout(8, TimeUnit.SECONDS)
        .readTimeout(10, TimeUnit.SECONDS)
        .callTimeout(20, TimeUnit.SECONDS)
        .build()

    /** For actions that are sent once more when unreachable: each of the two tries gets 10 s. */
    private val resendHttp: OkHttpClient = http.newBuilder()
        .callTimeout(10, TimeUnit.SECONDS)
        .build()

    private val reachHttp: OkHttpClient = http.newBuilder()
        .callTimeout(reachCheckMs, TimeUnit.MILLISECONDS)
        .build()

    suspend fun info(): ApiResult<Info> = getJson("info", auth = false)

    /** GET /info with a short whole-call limit (5 s), for "is it still at the saved address" in the look-up. */
    suspend fun reachCheck(): ApiResult<Info> = getJson("info", auth = false, client = reachHttp)

    suspend fun state(): ApiResult<DisplayState> = getJson("state")
    suspend fun getSettings(): ApiResult<Settings> = getJson("settings")

    /** GET /wifi/history (newer firmware; older answers 404, which comes back as UnexpectedStatus). */
    suspend fun wifiHistory(): ApiResult<WifiHistory> = getJson("wifi/history")

    /** Ok(null) when the display has no cover (404). Otherwise 4096 ARGB pixels (64x64, row-major). */
    suspend fun cover(): ApiResult<IntArray?> = call(build("cover.raw")) { r ->
        when (r.code) {
            200 -> {
                val bytes = r.body?.bytes()
                if (bytes == null || bytes.size != COVER_BYTES) ApiResult.Malformed
                else ApiResult.Ok(rgb565LeToArgb(bytes))
            }
            404 -> ApiResult.Ok(null)
            else -> null
        }
    }

    suspend fun putSettings(s: Settings): ApiResult<Unit> =
        send("PUT", "settings", ApiJson.encodeToString(s), 204, resend = true)

    /**
     * POST /clock/preview: shows the clock for 10 seconds (204); 409 when it cannot (busy, clock_not_set).
     * Sent once only, never re-sent: a late duplicate would show the clock again.
     */
    suspend fun clockPreview(): ApiResult<Unit> =
        call(build("clock/preview").post("".toRequestBody())) { r ->
            if (r.code == 204) ApiResult.Ok(Unit) else refusal(r)
        }

    /** mode: "on", "off" or "auto". */
    suspend fun power(mode: String): ApiResult<Unit> =
        send("POST", "power", ApiJson.encodeToString(PowerBody(mode)), 204, resend = true)

    /**
     * The display applies the link after the 204; poll state() to see the result. The token is not retained.
     * Sent once only, never re-sent: if the first POST arrived but its reply was lost, the display may already
     * have swapped the token for a new one, and a re-sent older token could undo a link that worked.
     */
    suspend fun linkSpotify(clientId: String, refreshToken: String): ApiResult<Unit> =
        send("POST", "spotify", ApiJson.encodeToString(SpotifyBody(clientId, refreshToken)), 204)

    suspend fun unlinkSpotify(): ApiResult<Unit> = send("DELETE", "spotify", null, 204)

    /** POST /nowplaying. Ok(true): the display wants the picture ({"cover":"send"}); Ok(false): it does not. */
    suspend fun nowPlaying(m: PhoneMessage): ApiResult<Boolean> =
        call(build("nowplaying").post(json(ApiJson.encodeToString(m)))) { r ->
            if (r.code != 200) null
            else try {
                ApiResult.Ok(ApiJson.decodeFromString<NowPlayingReply>(r.body?.string().orEmpty()).cover == "send")
            } catch (e: Exception) {
                ApiResult.Malformed
            }
        }

    /** POST /nowplaying/cover: the picture for [album] / [artist] (204). The names go in URL-encoded UTF-8 headers. */
    suspend fun phoneCover(jpeg: ByteArray, album: String, artist: String): ApiResult<Unit> =
        call(
            build("nowplaying/cover")
                .header("X-Album", headerEncode(album))
                .header("X-Artist", headerEncode(artist))
                .post(jpeg.toRequestBody("application/octet-stream".toMediaType())),
        ) { r -> if (r.code == 204) ApiResult.Ok(Unit) else refusal(r) }

    suspend fun reset(): ApiResult<Unit> = send("POST", "reset", "", 202)

    /**
     * POST /update: streams [file] as a fixed-length body and reports progress 0..1 on the calling thread of
     * the IO dispatcher. Uses its own limits (the display writes flash while it reads, so replies can be slow).
     * A 400 with an error body comes back as [ApiResult.Refused] like every other refusal.
     * A reply sent before the whole body was read cannot be read back (OkHttp 4.12 on HTTP/1.1 fails the call
     * when the write fails), so that case is [ApiResult.Unreachable]; the display reads the whole body first.
     * The one request that is not cancellable: as before, it runs to its end even if the caller goes away.
     */
    suspend fun updateFirmware(file: File, signature: String, onProgress: (Float) -> Unit): ApiResult<Unit> {
        val b = build("update").header("X-Update-Signature", signature)
            .post(ProgressFileBody(file, onProgress))
        val updateHttp = http.newBuilder()
            .callTimeout(0, TimeUnit.SECONDS)
            .writeTimeout(30, TimeUnit.SECONDS)
            .readTimeout(60, TimeUnit.SECONDS)
            .retryOnConnectionFailure(false)
            .build()
        return withContext(Dispatchers.IO) {
            try {
                updateHttp.newCall(b.build()).execute().use { r ->
                    mapResponse(r, badRequestIsRefusal = true) { if (it.code == 200) ApiResult.Ok(Unit) else refusal(it) }
                }
            } catch (e: IOException) {
                ApiResult.Unreachable
            } catch (e: Exception) {
                ApiResult.Malformed
            }
        }
    }

    private fun refusal(r: Response): ApiResult<Unit>? {
        val reason = badReason(r)
        return if (reason.isNotEmpty()) ApiResult.Refused(r.code, reason) else null
    }

    private fun build(path: String, auth: Boolean = true): Request.Builder {
        val b = Request.Builder().url(baseUrl.newBuilder().addPathSegments(path).build())
        if (auth && deviceKey != null) b.header("X-Device-Key", deviceKey)
        return b
    }

    /** Percent-encoded (spaces as %20, which the display decodes), so any text is safe in a header. */
    private fun headerEncode(s: String): String = URLEncoder.encode(s, "UTF-8").replace("+", "%20")

    private fun json(body: String): RequestBody = body.toRequestBody(JSON)

    private suspend inline fun <reified T> getJson(
        path: String, auth: Boolean = true, client: OkHttpClient = http,
    ): ApiResult<T> =
        call(build(path, auth), client) { r ->
            if (r.code != 200) null
            else try {
                ApiResult.Ok(ApiJson.decodeFromString<T>(r.body?.string().orEmpty()))
            } catch (e: Exception) {
                ApiResult.Malformed
            }
        }

    /**
     * With [resend], the request is sent once more (10 s limit each) if the first try was Unreachable. A cancelled
     * caller never reaches the second try: the first throws the cancellation, and the check below catches a
     * cancellation that lands just after the first try came back.
     */
    private suspend fun send(
        method: String, path: String, body: String?, okCode: Int, resend: Boolean = false,
    ): ApiResult<Unit> {
        val b = build(path)
        b.method(method, body?.let { json(it) })
        val client = if (resend) resendHttp else http
        val first = call(b, client) { r -> if (r.code == okCode) ApiResult.Ok(Unit) else null }
        if (!resend || first !is ApiResult.Unreachable) return first
        currentCoroutineContext().ensureActive()
        return call(b, client) { r -> if (r.code == okCode) ApiResult.Ok(Unit) else null }
    }

    /**
     * Runs the request on OkHttp's own threads and suspends until it ends. Cancelling the caller cancels the
     * request at once; the late "Canceled" failure, or a reply that arrives after the cancel, is dropped (its
     * body closed), so a cancelled request never comes back as Unreachable.
     * [handle] returns null for "not my status"; common statuses are mapped here.
     */
    private suspend fun <T> call(
        b: Request.Builder,
        client: OkHttpClient = http,
        handle: (Response) -> ApiResult<T>?,
    ): ApiResult<T> {
        currentCoroutineContext().ensureActive()
        val c = try {
            client.newCall(b.build())
        } catch (e: Exception) {
            return ApiResult.Malformed
        }
        return suspendCancellableCoroutine { cont ->
            cont.invokeOnCancellation { c.cancel() }
            c.enqueue(object : Callback {
                override fun onFailure(call: Call, e: IOException) {
                    cont.resume(ApiResult.Unreachable) // ignored when the caller was cancelled
                }

                override fun onResponse(call: Call, response: Response) {
                    val result = try {
                        response.use { r -> mapResponse(r, badRequestIsRefusal = false, handle) }
                    } catch (e: IOException) {
                        ApiResult.Unreachable
                    } catch (e: Exception) {
                        ApiResult.Malformed
                    }
                    cont.resume(result) // ignored when the caller was cancelled; the body is closed above
                }
            })
        }
    }

    private fun <T> mapResponse(
        r: Response, badRequestIsRefusal: Boolean, handle: (Response) -> ApiResult<T>?,
    ): ApiResult<T> = when {
        r.code == 401 -> ApiResult.Unauthorized
        r.code == 400 && !badRequestIsRefusal -> ApiResult.BadRequest(badReason(r))
        else -> handle(r) ?: ApiResult.UnexpectedStatus(r.code)
    }

    private fun badReason(r: Response): String = try {
        ApiJson.decodeFromString<ErrorBody>(r.body?.string().orEmpty()).error
    } catch (e: Exception) {
        ""
    }

    /** Fixed-length file body (never chunked) that reports how much has been handed to the socket. */
    private class ProgressFileBody(private val file: File, private val onProgress: (Float) -> Unit) : RequestBody() {
        override fun contentType() = "application/octet-stream".toMediaType()
        override fun contentLength() = file.length()
        override fun writeTo(sink: BufferedSink) {
            val total = file.length()
            var sent = 0L
            onProgress(0f)
            file.inputStream().use { input ->
                val buf = ByteArray(8192)
                while (true) {
                    val n = input.read(buf)
                    if (n < 0) break
                    sink.write(buf, 0, n)
                    sent += n
                    onProgress(if (total == 0L) 1f else sent.toFloat() / total)
                }
            }
            onProgress(1f)
        }
    }

    companion object {
        const val COVER_BYTES = 64 * 64 * 2
        const val REACH_CHECK_MS = 5000L
        private val JSON = "application/json; charset=utf-8".toMediaType()

        /** Accepts "host" (port 80) or "host:port". */
        fun baseUrl(hostPort: String): HttpUrl = "http://$hostPort/".toHttpUrl()

        fun rgb565LeToArgb(raw: ByteArray): IntArray = IntArray(raw.size / 2) { i ->
            val v = (raw[2 * i].toInt() and 0xFF) or ((raw[2 * i + 1].toInt() and 0xFF) shl 8)
            val r5 = (v shr 11) and 0x1F
            val g6 = (v shr 5) and 0x3F
            val b5 = v and 0x1F
            val r = (r5 shl 3) or (r5 shr 2)
            val g = (g6 shl 2) or (g6 shr 4)
            val b = (b5 shl 3) or (b5 shr 2)
            (0xFF shl 24) or (r shl 16) or (g shl 8) or b
        }
    }
}
