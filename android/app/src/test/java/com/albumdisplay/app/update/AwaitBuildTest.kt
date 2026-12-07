package com.albumdisplay.app.update

import com.albumdisplay.app.api.ApiResult
import com.albumdisplay.app.api.Info
import kotlinx.coroutines.delay
import kotlinx.coroutines.test.TestScope
import kotlinx.coroutines.test.runTest
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class AwaitBuildTest {
    private fun TestScope.clock(): () -> Long = { testScheduler.currentTime }

    private fun info(build: Int?) = ApiResult.Ok(Info("AlbumDisplay-3F2A", "0.2.0", 1, true, build))

    @Test fun unreachableThenNewBuildIsUpdated() = runTest {
        val seq = listOf(ApiResult.Unreachable, ApiResult.Unreachable, ApiResult.Unreachable, info(3)).iterator()
        val r = awaitBuild({ seq.next() }, target = 3, previous = 2, clock = clock())
        assertEquals(UpdateOutcome.Updated, r)
        assertEquals(6_000L, testScheduler.currentTime)
    }

    @Test fun oldBuildBrieflyThenNewIsUpdated() = runTest {
        val r = awaitBuild({ if (testScheduler.currentTime < 8_000) info(2) else info(3) }, target = 3, previous = 2, clock = clock())
        assertEquals(UpdateOutcome.Updated, r)
        assertEquals(8_000L, testScheduler.currentTime)
    }

    @Test fun oldBuildAfterGraceIsRolledBack() = runTest {
        val r = awaitBuild({ info(2) }, target = 3, previous = 2, clock = clock())
        assertEquals(UpdateOutcome.RolledBack, r)
        assertTrue(testScheduler.currentTime >= 10_000L)
        assertTrue(testScheduler.currentTime < 90_000L)
    }

    @Test fun missingBuildCountsAsOld() = runTest {
        val r = awaitBuild({ info(null) }, target = 3, previous = 2, clock = clock())
        assertEquals(UpdateOutcome.RolledBack, r)
    }

    @Test fun missingBuildThenNewIsUpdated() = runTest {
        val r = awaitBuild({ if (testScheduler.currentTime < 4_000) info(null) else info(3) }, target = 3, previous = 2, clock = clock())
        assertEquals(UpdateOutcome.Updated, r)
    }

    @Test fun neverReachableIsNoAnswerAtTimeout() = runTest {
        val r = awaitBuild({ ApiResult.Unreachable }, target = 3, previous = 2, clock = clock())
        assertEquals(UpdateOutcome.NoAnswer, r)
        assertEquals(90_000L, testScheduler.currentTime)
    }

    @Test fun slowPollsThatNeverAnswerStillEndAtTheTimeout() = runTest {
        val r = awaitBuild({ delay(5_000); ApiResult.Unreachable }, target = 3, previous = 2, clock = clock())
        assertEquals(UpdateOutcome.NoAnswer, r)
        assertEquals(90_000L, testScheduler.currentTime)
    }

    @Test fun aSingleHungPollCannotHoldTheWaitPastTheTimeout() = runTest {
        val r = awaitBuild({ delay(10_000_000); ApiResult.Unreachable }, target = 3, previous = 2, clock = clock())
        assertEquals(UpdateOutcome.NoAnswer, r)
        assertEquals(90_000L, testScheduler.currentTime)
    }

    @Test fun oldBuildFromSlowPollsIsRolledBackOnlyAfterGraceInElapsedTime() = runTest {
        val r = awaitBuild({ delay(5_000); info(2) }, target = 3, previous = 2, clock = clock())
        assertEquals(UpdateOutcome.RolledBack, r)
        // polls return at 5 s (inside grace) and 12 s (past it)
        assertEquals(12_000L, testScheduler.currentTime)
    }
}
