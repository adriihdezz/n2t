package org.n2t.android

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotSame
import org.junit.Assert.assertNull
import org.junit.Assert.assertSame
import org.junit.Assert.assertTrue
import org.junit.Test

class ViewportMathTest {
    private val output = Output(1000, 800, ScalePreset.NORMAL.factor)

    @Test fun horizontalSwipeSwitchesOnceAfterDensityScaledTravel() {
        val left = TabSwipe(Cursor(200f, 50f), 2f)
        assertNull(left.update(Cursor(105f, 51f)))
        assertEquals('n', left.update(Cursor(104f, 73f)))
        assertNull(left.update(Cursor(10f, 50f)))
        assertNull(left.update(Cursor(400f, 50f)))
        val right = TabSwipe(Cursor(10f, 80f), 1f)
        assertEquals('p', right.update(Cursor(60f, 60f)))
    }

    @Test fun verticalOrDiagonalTravelCannotTurnIntoATabSwipe() {
        for (x in listOf(5f, 60f)) {
            val swipe = TabSwipe(Cursor(0f, 0f), 1f)
            assertNull(swipe.update(Cursor(x, -50f)))
            assertNull(swipe.update(Cursor(120f, 0f)))
        }
    }

    @Test fun fingerScrollIgnoresTapJitterThenKeepsFractionalStepsAndStopsEachMovedAxis() {
        val start = Cursor(20f, 60f)
        assertNull(scrollDelta(start, Cursor(23f, 64f), 2f, 5))
        val point = Cursor(20f, 44f)
        val first = requireNotNull(scrollDelta(start, point, 2f, 5))
        assertEquals(-0.25f, first.dy, 0f)
        assertEquals(64, first.stops)
        val next = requireNotNull(scrollDelta(point, Cursor(21f, 44f), 2f, 0))
        assertEquals(1f / 64f, next.dx, 0f)
        assertEquals(32, next.stops)
        assertEquals(96, requireNotNull(scrollDelta(start, Cursor(21f, 44f), 2f, 5)).stops)
        assertNull(scrollDelta(point, point, 2f, 0))
    }

    @Test fun trackpadScrollContinuesWithDecreasingFrameDeltasAndStopsBothAxes() {
        val cursor = Cursor(250f, 200f)
        val gesture = RecordingGesture(cursor)
        gesture.update(contacts.take(2))
        gesture.update(contacts.take(2).map { Cursor(it.x + 16f, it.y - 24f) })
        assertEquals(listOf(Scroll(cursor, 0.5f, -0.75f)), gesture.events)
        assertTrue(gesture.release(inTime = false, speed = 2400f, minimum = 50))
        assertTrue(gesture.flinging)
        assertEquals(1, gesture.events.size)

        // Cumulative offsets from release at successive animation frames.
        gesture.frame(18, -30, finished = false)
        gesture.frame(30, -50, finished = false)
        gesture.frame(37, -62, finished = false)
        gesture.frame(40, -67, finished = true)
        assertFalse(gesture.flinging)
        gesture.frame(41, -68, finished = true)
        gesture.cancel()

        assertEquals(listOf(
            Scroll(cursor, 0.5f, -0.75f),
            Scroll(cursor, 18f / 32f, -30f / 32f),
            Scroll(cursor, 12f / 32f, -20f / 32f),
            Scroll(cursor, 7f / 32f, -12f / 32f),
            Scroll(cursor, 3f / 32f, -5f / 32f),
            Scroll(cursor, 0f, 0f, STOP_X or STOP_Y),
        ), gesture.events)
    }

    @Test fun cancellingFlingStopsOnlyTheUsedAxisAndIgnoresLaterFrames() {
        val cursor = Cursor(250f, 200f)
        val gesture = RecordingGesture(cursor)
        gesture.update(contacts.take(2))
        gesture.update(contacts.take(2).map { Cursor(it.x, it.y + 16f) })
        assertTrue(gesture.release(inTime = false, speed = 900f, minimum = 50))
        gesture.frame(0, 12, finished = false)
        gesture.cancel()
        assertFalse(gesture.flinging)
        gesture.frame(0, 20, finished = false)
        gesture.frame(0, 25, finished = true)
        gesture.cancel()

        assertEquals(listOf(
            Scroll(cursor, 0f, 0.5f),
            Scroll(cursor, 0f, 12f / 32f),
            Scroll(cursor, 0f, 0f, STOP_Y),
        ), gesture.events)
    }

    @Test fun scrollReleasedBelowMinimumSpeedStopsWithoutInertia() {
        val cursor = Cursor(250f, 200f)
        val gesture = RecordingGesture(cursor)
        gesture.update(contacts.take(2))
        gesture.update(contacts.take(2).map { Cursor(it.x + 16f, it.y) })
        assertFalse(gesture.release(inTime = false, speed = 49f, minimum = 50))
        assertFalse(gesture.flinging)
        gesture.frame(12, 0, finished = false)

        assertEquals(listOf(Scroll(cursor, 0.5f, 0f), Scroll(cursor, 0f, 0f, STOP_X)), gesture.events)
    }

    @Test fun longPressArmsSilentlyAndRightClicksOnLift() {
        val gesture = RecordingGesture()
        val anchor = contacts.first()
        gesture.update(listOf(anchor))
        assertTrue(gesture.arm())
        assertTrue(gesture.events.isEmpty())
        assertFalse(gesture.release(inTime = false, speed = 0f, minimum = 50))
        assertEquals(listOf(Pointer(anchor, PRESS, RIGHT), Pointer(anchor, RELEASE, RIGHT)), gesture.events)
    }

    @Test fun movingAnArmedLongPressStartsALeftDragAtTheAnchor() {
        val gesture = RecordingGesture()
        val anchor = contacts.first()
        val jitter = Cursor(anchor.x + 2f, anchor.y)
        val moved = Cursor(anchor.x + 16f, anchor.y)
        gesture.update(listOf(anchor))
        assertTrue(gesture.arm())
        gesture.update(listOf(jitter))
        assertTrue(gesture.events.isEmpty())
        gesture.update(listOf(moved))
        assertEquals(listOf(Pointer(anchor, PRESS, LEFT), Pointer(moved, MOVE, LEFT)), gesture.events)
        assertFalse(gesture.release(inTime = false, speed = 0f, minimum = 50))
        assertEquals(listOf(
            Pointer(anchor, PRESS, LEFT), Pointer(moved, MOVE, LEFT), Pointer(moved, RELEASE, LEFT),
        ), gesture.events)
    }

    @Test fun timedTwoAndThreeFingerTapsClickAtTheirCentroids() {
        for ((count, point, button) in listOf(
            Triple(2, Cursor(130f, 200f), RIGHT),
            Triple(3, Cursor(160f, 210f), MIDDLE),
        )) {
            val gesture = RecordingGesture()
            for (size in 1..count) gesture.update(contacts.take(size))
            assertTrue(gesture.events.isEmpty())
            assertFalse(gesture.release(inTime = true, speed = 0f, minimum = 50))
            assertEquals(listOf(Pointer(point, PRESS, button), Pointer(point, RELEASE, button)), gesture.events)
        }
    }

    @Test fun threeFingerHorizontalSwipesOnlySwitchTabsOnce() {
        for ((distance, suffix) in listOf(-64f to 'n', 64f to 'p')) {
            val gesture = RecordingGesture()
            for (size in 1..3) gesture.update(contacts.take(size))
            gesture.update(contacts.map { Cursor(it.x + distance, it.y) })
            gesture.update(contacts.map { Cursor(it.x + distance * 1.5f, it.y) })
            assertFalse(gesture.release(inTime = true, speed = 0f, minimum = 50))
            assertEquals(listOf(suffix), gesture.events)
        }
    }

    @Test fun multiFingerLiftDoesNotClickAfterTimeoutOrTravelPastTapSlop() {
        for (count in 2..3) {
            val gesture = RecordingGesture()
            gesture.update(contacts.take(count))
            assertFalse(gesture.release(inTime = false, speed = 0f, minimum = 50))
            assertTrue(gesture.events.isEmpty())
        }

        val gesture = RecordingGesture()
        gesture.update(contacts)
        gesture.update(contacts.map { Cursor(it.x + 20f, it.y) })
        assertFalse(gesture.release(inTime = true, speed = 0f, minimum = 50))
        assertTrue(gesture.events.isEmpty())
    }

    @Test fun presetsRoundLogicalPixelsWithoutCollapsingSmallSurfaces() {
        assertEquals(ScalePreset.NATIVE, ScalePreset.defaultFor(1f))
        assertEquals(ScalePreset.NORMAL, ScalePreset.defaultFor(2f))
        assertEquals(ScalePreset.NORMAL, ScalePreset.defaultFor(3.5f))
        assertEquals(listOf(1.4f, 2f, 2.5f, 1f), ScalePreset.entries.map { it.factor })
        assertEquals(listOf(771, 540, 432, 1080), ScalePreset.entries.map {
            Output(1080, 1920, it.factor).width
        })
        assertEquals(400, output.height)
        assertEquals(1, Output(1, 1, ScalePreset.LARGE.factor).height)
    }

    @Test fun onlyResizeReplacesOutputEvenWhenLogicalDimensionsRoundToTheSameSize() {
        val frame = ViewerSurface.Viewport(output)
        val moved = frame.copy(zoom = Zoom(2f), cursor = Cursor(20f, 30f))
        assertNotSame(frame, moved)
        assertSame(frame.output, moved.output)
        val resized = Output(999, 800, 2f)
        assertEquals(output.width, resized.width)
        assertNotSame(frame.output, resized)
        assertFalse(Fit(output, 500, 400).matches(Fit(resized, 500, 400)))
    }

    @Test fun pinchKeepsTheRemotePointUnderTheMovingFingers() {
        val base = Fit(output, 500, 400)
        val start = Cursor(300f, 250f)
        val end = Cursor(400f, 280f)
        val fit = Fit(output, 500, 400, base.zoomAt(start, end, 2f))
        assertEquals(4f, fit.scale, 0f)
        assertEquals(base.x(start.x), fit.x(end.x), 0.001f)
        assertEquals(base.y(start.y), fit.y(end.y), 0.001f)
        assertEquals(Zoom(), fit.zoomAt(end, start, 0.01f))
        assertEquals(4f, fit.zoomAt(end, start, 10f).factor, 0f)
    }

    @Test fun panStopsAtEdgesAndCentersTheLetterboxedAxis() {
        val base = Fit(output, 500, 100, Zoom(2f))
        val zoom = base.zoomAt(output.center, Cursor(-2000f, 3000f), 1f)
        val fit = Fit(output, 500, 100, zoom)
        assertEquals(-1000f, fit.left, 0f)
        assertEquals(200f, fit.top, 0f)
        assertFalse(fit.contains(0f, 199f))
        assertTrue(fit.contains(0f, 200f))
        assertEquals(250f, fit.x(0f), 0f)
        assertEquals(499f, fit.x(2000f), 0f)
        assertEquals(0f, fit.y(-1f), 0f)
        assertEquals(99f, fit.y(800f), 0f)
    }

    @Test fun twoFingerTouchPanClampsAtTheEdgeAndKeepsTheLetterboxCentered() {
        val gesture = RecordingGesture(target = Fit(output, 500, 100, Zoom(2f)))
        gesture.update(listOf(Cursor(720f, 300f), Cursor(760f, 300f)))
        gesture.update(listOf(Cursor(20f, 580f), Cursor(60f, 580f)))
        val zoom = gesture.events.single() as Zoom
        val fit = Fit(output, 500, 100, zoom)
        assertEquals(2f, zoom.factor, 0f)
        assertEquals(-1000f, fit.left, 0f)
        assertEquals(200f, fit.top, 0f)
        assertFalse(gesture.release(inTime = true, speed = 0f, minimum = 50))
        assertEquals(listOf(zoom), gesture.events)
    }

    @Test fun pinchAfterClampedPanKeepsTheRemotePointUnderTheFingers() {
        val target = Fit(Output(1000, 1000, 1f), 1000, 1000, Zoom(2f))
        val gesture = RecordingGesture(target = target)
        val center = Cursor(600f, 500f)
        gesture.update(listOf(Cursor(140f, center.y), Cursor(260f, center.y)))
        gesture.update(listOf(Cursor(740f, center.y), Cursor(860f, center.y)))
        gesture.update(listOf(Cursor(540f, center.y), Cursor(660f, center.y)))
        val before = target.withZoom(gesture.events.last() as Zoom)

        gesture.update(listOf(Cursor(528f, center.y), Cursor(672f, center.y)))
        val after = target.withZoom(gesture.events.last() as Zoom)
        assertEquals(2.4f, after.zoom.factor, 0.001f)
        assertEquals(before.x(center.x), after.x(center.x), 0.001f)
        assertEquals(before.y(center.y), after.y(center.y), 0.001f)
    }

    @Test fun cursorStaysInTheVisibleImageAtEveryZoom() {
        val base = Fit(output, 200, 400)
        assertEquals(Cursor(300f, 799f), base.clamp(Cursor(-50f, 900f)))
        assertEquals(Cursor(699f, 0f), base.clamp(Cursor(950f, -1f)))
        val zoomed = Fit(output, 200, 400, Zoom(3f))
        assertEquals(Cursor(999f, 0f), zoomed.clamp(Cursor(1600f, -100f)))
        assertEquals(output.center, zoomed.clamp(output.center))
    }

    @Test fun staleTargetsCannotInheritGestures() {
        val fit = Fit(output, 500, 400, stamp = DesktopStamp(1, 2))
        assertTrue(fit.matches(Fit(output, 500, 400, Zoom(2f), DesktopStamp(1, 2))))
        assertFalse(fit.matches(Fit(output, 500, 400, stamp = DesktopStamp(2, 2))))
        assertFalse(fit.matches(Fit(output, 500, 400, stamp = DesktopStamp(1, 3))))
        assertFalse(fit.matches(null))
        assertFalse(Fit(output, 500, 400, root = 1).matches(Fit(output, 500, 400, root = 2)))
    }

    @Test fun pasteNormalizesMixedLineEndingsWithoutChangingOtherCharacters() {
        assertEquals("a\n\nb\nc\t ", normalizePaste("a\r\n\rb\nc\t "))
    }

    @Test fun retryOnlyAnEstablishedLostConnectionThreeTimes() {
        assertEquals(listOf(null, 1000L, 2000L, 4000L, null), (-1..3).map {
            reconnectDelayMillis(it, "Connection lost", true)
        })
        assertNull(reconnectDelayMillis(0, "Connection lost", false))
        for (reason in listOf("Disconnected", "SSH authentication failed.",
                "SSH host key does not match the saved fingerprint.", "Unable to establish a secure connection",
                "Cannot reach the SSH host. Check the address, port and network.", "Connection lost!"))
            assertNull(reconnectDelayMillis(0, reason, true))
    }

    private class RecordingGesture(
        cursor: Cursor? = null,
        target: Fit = Fit(Output(500, 400, 1f), 500, 400),
    ) : ViewerGesture(target, cursor, 1f, 5) {
        val events = mutableListOf<Any>()

        override fun pointer(point: Cursor, action: Int, button: Int): Boolean {
            events.add(Pointer(point, action, button))
            return true
        }

        override fun scroll(point: Cursor, dx: Float, dy: Float, stops: Int) {
            events.add(Scroll(point, dx, dy, stops))
        }

        override fun transform(zoom: Zoom) {
            events.add(zoom)
        }

        override fun switchTab(suffix: Char) {
            events.add(suffix)
        }
    }

    private data class Pointer(val point: Cursor, val action: Int, val button: Int)
    private data class Scroll(val point: Cursor, val dx: Float, val dy: Float, val stops: Int = 0)

    private companion object {
        val contacts = listOf(Cursor(100f, 180f), Cursor(160f, 220f), Cursor(220f, 230f))
        const val MOVE = 0
        const val PRESS = 1
        const val RELEASE = 2
        const val LEFT = 1
        const val MIDDLE = 2
        const val RIGHT = 3
        const val STOP_X = 32
        const val STOP_Y = 64
    }
}
