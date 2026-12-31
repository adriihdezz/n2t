package org.n2t.android

import org.junit.Assert.*
import org.junit.Test

class AndroidTransportTest {
    @Test fun reconnectBacksOffAndStopsAfterThreeAttempts() {
        assertEquals(listOf(1000L, 2000L, 4000L), (0..2).map {
            reconnectDelayMillis(it, "Connection lost", true)
        })
        assertNull(reconnectDelayMillis(3, "Connection lost", true))
        assertNull(reconnectDelayMillis(0, "Connection lost", false))
    }

    @Test fun authenticationAndHostKeyFailuresStopRetriesImmediately() {
        for (attempt in 0..2) {
            assertNull(reconnectDelayMillis(attempt, "SSH authentication failed.", true))
            assertNull(reconnectDelayMillis(attempt, "SSH host key does not match the saved fingerprint.", true))
        }
    }

    @Test fun pendingWorkspaceErrorTakesPrecedenceOverTransportLossUntilTheNextScene() {
        for (error in listOf("Workspace request denied", "Workspace request rejected (-71)")) {
            val failure = connectionFailure(error, transportLost = true)
            assertEquals(error, failure)
            assertNull(reconnectDelayMillis(0, failure, true))
        }
        assertEquals(1000L, reconnectDelayMillis(0, connectionFailure(null, transportLost = true), true))
        assertNull(reconnectDelayMillis(0, connectionFailure(null, transportLost = false), true))
    }

    @Test fun pasteRequiresANonemptyPaintAndTheOriginalAuthorityAtTransmission() {
        val output = Output(800, 600, 1f)
        val writer = Any()
        val focus = Any()
        val stamp = DesktopStamp(1, 5)
        val empty = Fit(output, 800, 600, stamp = stamp, inputEpoch = 0)
        assertFalse(ControlTarget(empty, writer, focus).canReadClipboard(empty, writer, focus, true, false))

        val frame = Fit(output, 800, 600, stamp = stamp)
        val target = ControlTarget(frame, writer, focus)
        assertTrue(target.canReadClipboard(frame, writer, focus, true, false))
        assertFalse(target.canReadClipboard(empty, writer, focus, true, false))
        assertFalse(target.canReadClipboard(frame, writer, Any(), true, false))
        assertFalse(target.canReadClipboard(frame, Any(), focus, true, false))
        assertFalse(target.canReadClipboard(frame, writer, focus, false, false))
        assertFalse(target.canReadClipboard(frame, writer, focus, true, true))
    }

    @Test fun queuedInputSurvivesResizeButNeverRootReplacement() {
        val painted = NativeClient.RootSize(800, 600)
        val resized = painted.resize(400, 300).resize(800, 600)
        assertNotSame(painted, resized)
        assertTrue(painted.sameRoot(resized))
        val replacement = NativeClient.RootSize(800, 600)
        assertFalse(painted.sameRoot(replacement))
        assertFalse(resized.sameRoot(replacement))
    }

    @Test fun mobileStateRejectsStaleLaunchAndMismatchedInputEpoch() {
        val current = MobileKey(9, "a".repeat(32))
        val stale = current.copy(launch = "b".repeat(32))
        val body = """
            {"sessions":[{"id":9,"launch":"${current.launch}","name":"desk","program":"sh",
              "persistent":false,"viewers":1,"writers":1,"activity":0}],"folders":[]}
        """.trimIndent().encodeToByteArray()

        val state = MobileState.decode(1, current, 5, body)
        assertTrue(state.matches(DesktopStamp(2, 5)))
        assertFalse(state.matches(DesktopStamp(2, 4)))
        assertThrows(IllegalArgumentException::class.java) {
            MobileState.decode(1, stale, 5, body)
        }
    }

    @Test fun onlyACommitAfterFlushAndItsPostCompleteTypingSamples() {
        val timings = TypingTimings()
        assertNull(timings.summary())
        val ms = 1_000_000L
        timings.sent(0, ms, 2 * ms)
        timings.committed(3 * ms)
        timings.flushed(4 * ms)
        timings.posted(5 * ms)
        assertFalse(timings.summary()!!.contains("post"))
        timings.committed(10 * ms)
        timings.committed(11 * ms)
        timings.sent(11 * ms, 14 * ms, 15 * ms)
        timings.flushed(16 * ms)
        timings.posted(19 * ms)
        val summary = timings.summary()!!
        assertTrue(summary.contains("Input queue (n=2) avg 2.00, p50 1.00, p95 3.00, p99 3.00 ms"))
        assertTrue(summary.contains("Flush to next commit (n=1) avg 6.00"))
        assertTrue(summary.contains("Commit to surface post (n=1) avg 9.00"))
        assertTrue(summary.contains("(estimate) (n=1) avg 19.00"))
        timings.cancelPending()
        timings.committed(20 * ms)
        timings.posted(21 * ms)
        assertEquals(summary, timings.summary())
    }

    @Test fun aggregateWindowsAreBoundedAndStaleFramesExpire() {
        val t = TypingTimings()
        t.sent(0, 123456789L, 123456790L)
        repeat(128) { t.sent(it * 1_000_000L, 128_000_000L, 129_000_000L) }
        t.flushed(203000000L)
        t.committed(6_000_000_000L)
        t.posted(6_000_000_001L)
        val summary = t.summary()!!
        assertTrue(summary.contains("Input queue (n=128) avg 64.50, p50 64.00, p95 122.00, p99 127.00 ms"))
        assertTrue(summary.contains("Local flush (n=128)"))
        assertFalse(summary.contains("commit"))
        assertFalse(summary.contains("123456789"))
    }

    @Test fun probesAreRateLimitedAndOnlyAcceptOneMatchingPong() {
        val t = TypingTimings()
        val first = checkNotNull(t.probe(0))
        assertNull(t.probe(1))
        val next = checkNotNull(t.probe(5_000_000_000))
        t.pong(first, 5_001_000_000)
        assertNull(t.summary())
        t.pong(next, 5_025_000_000)
        t.pong(next, 5_035_000_000)
        assertEquals("- Protocol RTT (n=1) avg 25.00, p50 25.00, p95 25.00, p99 25.00 ms", t.summary())
    }
}
