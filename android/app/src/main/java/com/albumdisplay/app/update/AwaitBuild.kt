package com.albumdisplay.app.update

import com.albumdisplay.app.api.ApiResult
import com.albumdisplay.app.api.Info
import kotlinx.coroutines.delay

enum class UpdateOutcome { Updated, RolledBack, NoAnswer }

/**
 * Polls /info after a firmware upload until the display reports [target]. The display may still answer with
 * the [previous] build for a moment before it restarts, so that only counts as a rollback after [graceMs].
 * An answer without a build number counts as the old build.
 */
suspend fun awaitBuild(
    poll: suspend () -> ApiResult<Info>,
    target: Int,
    previous: Int,
    timeoutMs: Long = 90_000,
    intervalMs: Long = 2_000,
    graceMs: Long = 10_000,
): UpdateOutcome {
    val polls = (timeoutMs / intervalMs).toInt() + 1
    repeat(polls) { i ->
        val r = poll()
        if (r is ApiResult.Ok) {
            val build = r.value.build
            if (build == target) return UpdateOutcome.Updated
            val old = build == null || build == previous
            if (old && i * intervalMs >= graceMs) return UpdateOutcome.RolledBack
        }
        if (i < polls - 1) delay(intervalMs)
    }
    return UpdateOutcome.NoAnswer
}
