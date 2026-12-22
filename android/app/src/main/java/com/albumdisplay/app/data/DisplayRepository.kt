package com.albumdisplay.app.data

import com.albumdisplay.app.api.ApiResult
import com.albumdisplay.app.api.DisplayApi
import com.albumdisplay.app.api.DisplayState
import com.albumdisplay.app.spotify.SignInResult
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.firstOrNull
import kotlinx.coroutines.withTimeoutOrNull
import okhttp3.HttpUrl

class DisplayRepository(
    private val store: DeviceStore,
    private val finder: DisplayFinder,
    private val apiFactory: (HttpUrl, String?) -> DisplayApi,
) {
    /**
     * An api for the saved display, or null when none is saved. If the saved host does not answer /info
     * within 5 s ([DisplayApi.reachCheck]), looks the display up again by its saved name (10 s), stores the new
     * host and retries once. If it cannot be found, returns the api for the saved host (callers will see
     * Unreachable). So the look-up takes at most about 16 s.
     */
    suspend fun api(): DisplayApi? {
        val saved = store.saved.first() ?: return null
        val api = apiFactory(DisplayApi.baseUrl(saved.host), saved.deviceKey)
        if (api.reachCheck() !is ApiResult.Unreachable) return api

        val found = withTimeoutOrNull(DISCOVERY_MS + 1000) {
            finder.find(DISCOVERY_MS).firstOrNull { it.name == saved.name }
        } ?: return api
        if (found.host == saved.host) return api
        store.save(saved.copy(host = found.host))
        return apiFactory(DisplayApi.baseUrl(found.host), saved.deviceKey)
    }

    private companion object { const val DISCOVERY_MS = 10000L }
}

/**
 * Sends the sign-in's refresh token to the display. Only [SignInResult.Ok] sends anything; null otherwise.
 * The result of POST /spotify only means "accepted": call [awaitLinked] next.
 *
 * Token handling: the token lives only in the [signIn] argument and the request body. It is never stored
 * or logged, and it is sent once only ([DisplayApi.linkSpotify] never re-sends it); if the POST fails the
 * caller must sign in again.
 */
suspend fun linkDisplay(api: DisplayApi, signIn: SignInResult): ApiResult<Unit>? =
    if (signIn is SignInResult.Ok) api.linkSpotify(signIn.clientId, signIn.refreshToken) else null

enum class LinkOutcome {
    Linked, SaveFailed, NeedsRelink, Unauthorized, Timeout;

    /** The display took the request and has not refused it: after a [Timeout] it most likely runs on the new app. */
    val mayBeLinked get() = this == Linked || this == Timeout
}

/** Polls /state about once a second until the display reports spotify == "linked". */
suspend fun awaitLinked(api: DisplayApi, timeoutMs: Long = 15000): LinkOutcome =
    awaitLinked({ api.state() }, timeoutMs)

/**
 * `linked` succeeds at once. `needs_relink` and `spotify_link_save_failed` may be stale from before this
 * link request, so they only count after [graceMs], or sooner if the state differs from the first poll.
 */
suspend fun awaitLinked(
    poll: suspend () -> ApiResult<DisplayState>,
    timeoutMs: Long = 15000,
    intervalMs: Long = 1000,
    graceMs: Long = 5000,
): LinkOutcome {
    val polls = (timeoutMs / intervalMs).toInt() + 1
    var first: Pair<String, String>? = null
    repeat(polls) { i ->
        when (val r = poll()) {
            is ApiResult.Ok -> {
                val st = r.value.spotify to r.value.lastError
                if (first == null) first = st
                if (r.value.spotify == "linked") return LinkOutcome.Linked
                val trusted = i * intervalMs >= graceMs || st != first
                if (trusted) when {
                    r.value.lastError == "spotify_link_save_failed" -> return LinkOutcome.SaveFailed
                    r.value.spotify == "needs_relink" -> return LinkOutcome.NeedsRelink
                }
            }
            is ApiResult.Unauthorized -> return LinkOutcome.Unauthorized
            else -> {} // transient: keep polling
        }
        if (i < polls - 1) delay(intervalMs)
    }
    return LinkOutcome.Timeout
}
