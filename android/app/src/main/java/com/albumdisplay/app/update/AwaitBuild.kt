package com.albumdisplay.app.update

import com.albumdisplay.app.api.ApiResult
import com.albumdisplay.app.api.Info
import kotlinx.coroutines.delay
import kotlinx.coroutines.withTimeoutOrNull

enum class UpdateOutcome { Updated, RolledBack, NoAnswer }

/**
 * Polls /info after a firmware upload until the display reports [target]. [timeoutMs] and [graceMs] are elapsed
 * time (including the time each poll takes), and a hung poll is cut off at the timeout. The display may still
 * answer with the [previous] build for a moment before it restarts, so that only counts as a rollback once
 * [graceMs] has passed. An answer without a build number counts as the old build.
 * [clock] returns milliseconds and exists so tests can run on virtual time; the default is monotonic, so a change
 * of the phone's clock cannot shorten or lengthen the wait.
 */
suspend fun awaitBuild(
    poll: suspend () -> ApiResult<Info>,
    target: Int,
    previous: Int,
    timeoutMs: Long = 90_000,
    intervalMs: Long = 2_000,
    graceMs: Long = 10_000,
    clock: () -> Long = { System.nanoTime() / 1_000_000 },
): UpdateOutcome {
    val start = clock()
    while (true) {
        val remaining = timeoutMs - (clock() - start)
        if (remaining <= 0) return UpdateOutcome.NoAnswer
        val r = withTimeoutOrNull(remaining) { poll() } ?: return UpdateOutcome.NoAnswer
        val elapsed = clock() - start
        if (r is ApiResult.Ok) {
            val build = r.value.build
            if (build == target) return UpdateOutcome.Updated
            if ((build == null || build == previous) && elapsed >= graceMs) return UpdateOutcome.RolledBack
        }
        val left = timeoutMs - elapsed
        if (left <= 0) return UpdateOutcome.NoAnswer
        delay(minOf(intervalMs, left))
    }
}
