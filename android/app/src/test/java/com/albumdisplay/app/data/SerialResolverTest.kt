package com.albumdisplay.app.data

import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.async
import kotlinx.coroutines.awaitCancellation
import kotlinx.coroutines.delay
import kotlinx.coroutines.test.advanceUntilIdle
import kotlinx.coroutines.test.currentTime
import kotlinx.coroutines.test.runTest
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

@OptIn(ExperimentalCoroutinesApi::class)
class SerialResolverTest {
    @Test fun anAnswerIsPassedOn() = runTest {
        val r = SerialResolver<String, String>(limitMs = 2500) { delay(40); it.uppercase() }
        assertEquals("A", r.resolve("a"))
        assertEquals(40, currentTime)
    }

    @Test fun aLookUpThatNeverAnswersGivesNullAtTheLimitAndFreesTheNext() = runTest {
        val r = SerialResolver<String, String>(limitMs = 2500) { if (it == "hung") awaitCancellation() else it.uppercase() }
        val hung = async { r.resolve("hung") }
        val next = async { r.resolve("b") }
        advanceUntilIdle()
        assertEquals(true, hung.isCompleted)
        assertNull(hung.await())
        assertEquals("B", next.await())
        assertEquals(2500, currentTime)
    }

    @Test fun onlyOneLookUpRunsAtATime() = runTest {
        var running = 0
        var most = 0
        val r = SerialResolver<Int, Int>(limitMs = 2500) {
            running++
            most = maxOf(most, running)
            delay(100)
            running--
            it
        }
        val all = (1..3).map { async { r.resolve(it) } }
        assertEquals(listOf(1, 2, 3), all.map { it.await() })
        assertEquals(1, most)
        assertEquals(300, currentTime)
    }
}
