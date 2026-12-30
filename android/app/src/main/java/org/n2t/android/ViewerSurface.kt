package org.n2t.android

import android.content.ClipboardManager
import android.content.Context
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.Rect
import android.graphics.RectF
import android.graphics.Typeface
import android.os.SystemClock
import android.text.InputType
import android.view.HapticFeedbackConstants
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.SurfaceHolder
import android.view.SurfaceView
import android.view.VelocityTracker
import android.view.ViewConfiguration
import android.view.inputmethod.EditorInfo
import android.widget.OverScroller
import java.nio.ByteBuffer
import kotlin.math.abs
import kotlin.math.hypot
import kotlin.math.min
import kotlin.math.roundToInt

internal enum class ScalePreset(val factor: Float) {
    SMALL(1.4f), NORMAL(2f), LARGE(2.5f), NATIVE(1f);

    companion object {
        fun defaultFor(density: Float) = if (density >= 2f) NORMAL else NATIVE
    }
}

internal class Output(val pixelWidth: Int, val pixelHeight: Int, val scale: Float) {
    val width = (pixelWidth / scale).roundToInt().coerceAtLeast(1)
    val height = (pixelHeight / scale).roundToInt().coerceAtLeast(1)
    val center get() = Cursor(pixelWidth / 2f, pixelHeight / 2f)
}

internal data class Cursor(val x: Float, val y: Float)
internal data class Zoom(val factor: Float = 1f, val panX: Float = 0f, val panY: Float = 0f)

internal fun normalizePaste(text: String) = text.replace("\r\n", "\n").replace('\r', '\n')

internal class TabSwipe(private val start: Cursor, density: Float) {
    private val threshold = 48f * density
    private var finished = false

    fun update(point: Cursor): Char? {
        if (finished) return null
        val dx = point.x - start.x
        val dy = abs(point.y - start.y)
        if (abs(dx) < threshold && dy < threshold) return null
        finished = true
        if (abs(dx) < dy * 1.5f) return null
        return if (dx < 0) 'n' else 'p'
    }
}

internal class ScrollDelta(val dx: Float, val dy: Float) {
    val stops = (if (dx != 0f) 32 else 0) or (if (dy != 0f) 64 else 0)
}

internal fun scrollDelta(last: Cursor, point: Cursor, density: Float, slop: Int): ScrollDelta? {
    val dx = point.x - last.x
    val dy = point.y - last.y
    if (hypot(dx, dy) <= slop) return null
    val step = 32 * density
    return ScrollDelta(dx / step, dy / step)
}

// Points stay in contact order even if Android reorders the pointer indices.
internal abstract class ViewerGesture(val target: Fit, cursor: Cursor?, private val density: Float,
                                      private val slop: Int) {
    private enum class Motion { WAIT, ARMED, DRAG, CURSOR, SCROLL, PAN, PINCH, DONE }

    private val trackpad = cursor != null
    private var motion = Motion.WAIT
    private var origins = emptyList<Cursor>()
    val fingers get() = origins.size
    private var tap = true
    private var start = Cursor(0f, 0f)
    private var last = start
    private var touch = start
    private var span = 0f
    private var lastSpan = 0f
    private var swipe: TabSwipe? = null
    private var stops = 0
    private var point = cursor?.let(target::clamp) ?: start
    private var base = target
    private var zoom = target.zoom
    var flinging = false
        private set

    protected abstract fun pointer(point: Cursor, action: Int, button: Int): Boolean
    protected abstract fun scroll(point: Cursor, dx: Float, dy: Float, stops: Int)
    protected abstract fun transform(zoom: Zoom)
    protected abstract fun switchTab(suffix: Char)

    private fun stopMotion() {
        if (motion == Motion.DRAG) pointer(point, 2, 1)
        if (stops != 0) scroll(point, 0f, 0f, stops)
        stops = 0
    }

    fun arm(): Boolean {
        if (fingers != 1 || motion != Motion.WAIT || !tap) return false
        start = touch
        last = touch
        motion = Motion.ARMED
        return true
    }

    fun update(points: List<Cursor>): Cursor {
        val center = when (points.size) {
            1 -> points[0]
            2 -> Cursor((points[0].x + points[1].x) / 2, (points[0].y + points[1].y) / 2)
            else -> Cursor((points[0].x + points[1].x + points[2].x) / 3,
                (points[0].y + points[1].y + points[2].y) / 3)
        }
        if (motion == Motion.DONE || flinging) return center
        touch = center
        val distance = if (points.size == 2) points[0].distance(points[1]) else 0f
        if (tap && origins.indices.any { origins[it].distance(points[it]) > slop }) tap = false
        if (points.size > fingers) {
            stopMotion()
            tap = tap && motion == Motion.WAIT
            motion = Motion.WAIT
            origins = origins + points.drop(fingers)
            start = center
            last = center
            span = distance.coerceAtLeast(1f)
            if (!trackpad) point = center
            if (fingers == 2) base = target.withZoom(zoom)
            if (fingers == 3) swipe = TabSwipe(center, density)
            return center
        }
        if (fingers == 3) {
            swipe?.update(center)?.let {
                tap = false
                switchTab(it)
            }
            return center
        }
        if (fingers == 2 && !trackpad && (motion == Motion.PINCH || abs(distance - span) > 2 * slop)) {
            if (motion == Motion.PAN) {
                // Clamping may have discarded part of the pan since the second finger landed.
                base = target.withZoom(zoom)
                start = last
                span = lastSpan.coerceAtLeast(1f)
            }
            stopMotion()
            motion = Motion.PINCH
            zoom = base.zoomAt(start, center, distance / span)
            transform(zoom)
            return center
        }
        if (motion == Motion.WAIT || motion == Motion.ARMED) {
            if (center.distance(start) <= slop) return center
            motion = when {
                motion == Motion.ARMED -> if (pointer(point, 1, 1)) Motion.DRAG else Motion.DONE
                trackpad && fingers == 1 -> Motion.CURSOR
                !trackpad && zoom.factor > 1f -> Motion.PAN
                // Standalone scroll carries no coordinates, so position the pointer first.
                (!trackpad || target.root != 0) && !pointer(point, 0, 0) -> Motion.DONE
                else -> Motion.SCROLL
            }
        }
        if (motion == Motion.PAN) lastSpan = distance
        move(center)
        return center
    }

    private fun move(center: Cursor) {
        if (center == last) return
        val dx = center.x - last.x
        val dy = center.y - last.y
        when (motion) {
            Motion.DRAG, Motion.CURSOR -> {
                point = if (trackpad) target.clamp(Cursor(point.x + dx, point.y + dy)) else center
                pointer(point, 0, if (motion == Motion.DRAG) 1 else 0)
            }
            Motion.PAN -> {
                zoom = base.pan(zoom, dx, dy)
                transform(zoom)
            }
            Motion.SCROLL -> scrollDelta(last, center, density, 0)?.let {
                stops = stops or it.stops
                scroll(point, it.dx, it.dy, 0)
            }
            else -> Unit
        }
        last = center
    }

    val leftTap get() = motion == Motion.WAIT && tap && fingers == 1

    // The first lift ends the whole chord. Only a slide can outlive it.
    fun release(inTime: Boolean, speed: Float, minimum: Int): Boolean {
        if (flinging || motion == Motion.DONE) return false
        if (motion == Motion.ARMED || (motion == Motion.WAIT && tap && (fingers == 1 || inTime))) {
            val button = when {
                fingers == 3 -> 2
                fingers == 2 || motion == Motion.ARMED -> 3
                else -> 1
            }
            if (fingers > 1) point = target.clamp(start)
            if (pointer(point, 1, button)) pointer(point, 2, button)
        }
        if ((motion == Motion.PAN || motion == Motion.SCROLL) && speed > minimum) {
            flinging = true
            last = Cursor(0f, 0f)
        } else cancel()
        return flinging
    }

    fun frame(x: Int, y: Int, finished: Boolean) {
        if (!flinging) return
        move(Cursor(x.toFloat(), y.toFloat()))
        if (finished) cancel()
    }

    fun cancel(sendEnd: Boolean = true) {
        if (motion == Motion.DONE) return
        if (sendEnd) stopMotion()
        flinging = false
        motion = Motion.DONE
    }
}

private fun Cursor.distance(other: Cursor) = hypot(x - other.x, y - other.y)

internal class ViewerSurface(context: Context, status: (String, Boolean) -> Unit) :
    SurfaceView(context), SurfaceHolder.Callback {

    val client = NativeClient(this, status)
    private val canvasColor = context.getColor(R.color.n2t_bg)
    private val cursorOuter = context.getColor(R.color.n2t_rose)
    private val cursorInner = context.getColor(R.color.n2t_sand)
    var ctrl = false
    private val mods get() = if (ctrl) 2 else 0
    private var leaderEpoch = 0L
    private var leaderUntil = 0L
    data class Viewport(val output: Output? = null, val focused: Boolean = false,
                        val zoom: Zoom = Zoom(), val cursor: Cursor? = null) {
        val ready get() = output != null
    }

    @Volatile var viewport = Viewport()
        private set
    @Volatile private var painted: Fit? = null
    private val fit get() = painted?.takeIf { it.output === viewport.output }
    val presentedDesktop: DesktopStamp? get() = fit?.stamp
    private val density = resources.displayMetrics.density
    var scalePreset = ScalePreset.defaultFor(density)
        set(value) {
            if (value == field) return
            field = value
            viewport.output?.let { resize(it.pixelWidth, it.pixelHeight) }
        }
    var trackpadMode = false
        set(value) {
            if (value == field) return
            cancelGesture()
            field = value
            viewport = viewport.copy(cursor = if (value) viewport.output?.center else null)
        }

    fun resetZoom() {
        cancelGesture()
        viewport = viewport.copy(zoom = Zoom())
    }

    init {
        isFocusableInTouchMode = true
        contentDescription = "Remote session"
        holder.addCallback(this)
    }

    override fun surfaceCreated(holder: SurfaceHolder) {
        present(null, viewport)
    }

    override fun surfaceChanged(holder: SurfaceHolder, format: Int, width: Int, height: Int) {
        resize(width, height)
    }

    private fun resize(width: Int, height: Int) {
        cancelGesture()
        leaderEpoch = 0L
        val output = if (width > 0 && height > 0) Output(width, height, scalePreset.factor) else null
        viewport = Viewport(output, output != null && hasWindowFocus(),
            cursor = if (trackpadMode) output?.center else null)
    }

    override fun surfaceDestroyed(holder: SurfaceHolder) = resize(0, 0)

    override fun onWindowFocusChanged(focused: Boolean) {
        super.onWindowFocusChanged(focused)
        if (!focused) {
            leaderEpoch = 0L
            cancelGesture()
        }
        viewport = viewport.copy(focused = focused)
    }

    override fun onFocusChanged(focused: Boolean, direction: Int, previouslyFocusedRect: Rect?) {
        super.onFocusChanged(focused, direction, previouslyFocusedRect)
        if (!focused) {
            leaderEpoch = 0L
            cancelGesture()
        }
    }

    private val cursorPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.STROKE }

    fun present(scene: Scene?, frame: Viewport): Boolean {
        val canvas = holder.lockCanvas() ?: return false
        painted = try {
            canvas.drawColor(canvasColor)
            scene?.render(canvas, frame)?.also { bounds ->
                frame.cursor?.let {
                    val cursor = bounds.clamp(it)
                    cursorPaint.strokeWidth = 4 * density
                    cursorPaint.color = cursorOuter
                    canvas.drawCircle(cursor.x, cursor.y, 7 * density, cursorPaint)
                    cursorPaint.strokeWidth = 2 * density
                    cursorPaint.color = cursorInner
                    canvas.drawCircle(cursor.x, cursor.y, 7 * density, cursorPaint)
                }
            }
        } finally {
            holder.unlockCanvasAndPost(canvas)
        }
        val active = gesture
        if (active != null && !active.target.matches(fit)) {
            post { if (gesture === active) cancelGesture() }
        }
        return true
    }

    override fun onCheckIsTextEditor() = true

    override fun onCreateInputConnection(info: EditorInfo): ViewerInputConnection {
        info.inputType = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS or
            InputType.TYPE_TEXT_VARIATION_VISIBLE_PASSWORD
        info.imeOptions = EditorInfo.IME_FLAG_NO_EXTRACT_UI or EditorInfo.IME_FLAG_NO_PERSONALIZED_LEARNING or
            EditorInfo.IME_ACTION_DONE
        info.initialSelStart = 0
        info.initialSelEnd = 0
        return ViewerInputConnection(this)
    }

    fun leader() {
        key(44, 2, presentedDesktop ?: return)
    }

    fun newTab() = tabCommand('c')
    fun openTabs() = tabCommand('w')
    fun prevTab() = tabCommand('p')
    fun nextTab() = tabCommand('n')
    fun closeTab() = tabCommand('x')

    fun swipeTab(suffix: Char, stamp: DesktopStamp? = presentedDesktop) {
        if (stamp == null) return
        performHapticFeedback(HapticFeedbackConstants.KEYBOARD_TAP)
        tabCommand(suffix, stamp)
    }

    private fun tabCommand(suffix: Char, stamp: DesktopStamp? = presentedDesktop) {
        leaderEpoch = 0L
        client.tabCommand(stamp ?: return, suffix)
    }

    fun pasteClipboard() {
        leaderEpoch = 0L
        val target = fit ?: return
        if (!hasWindowFocus()) return
        val clip = try {
            context.getSystemService(ClipboardManager::class.java)?.primaryClip
        } catch (_: SecurityException) {
            return
        } ?: return
        if (clip.itemCount == 0) return
        val text = clip.getItemAt(0).text ?: return
        // Bound conversion by the protocol ceiling. JNI checks the negotiated UTF-8 byte limit.
        if (text.length > 16 * 1024 * 1024) return
        commit(normalizePaste(text.toString()), pasteTarget = target)
    }

    fun key(hid: Int, modifiers: Int = mods, stamp: DesktopStamp? = presentedDesktop) {
        leaderEpoch = 0L
        if (client.key(hid, modifiers, stamp) && stamp != null && hid == 44 && modifiers == 2) {
            leaderEpoch = stamp.epoch
            leaderUntil = SystemClock.elapsedRealtime() + 3000
        }
    }

    fun commit(text: String, pasteTarget: Fit? = null) {
        if (text.isEmpty()) return
        val epoch = leaderEpoch
        leaderEpoch = 0L
        if ('\u0000' in text) return
        if (pasteTarget != null) {
            if (pasteTarget.matches(fit)) client.text(text.toByteArray(Charsets.UTF_8), pasteTarget.stamp)
            return
        }
        val c = text.singleOrNull()
        val stamp = presentedDesktop
        if (c != null && stamp != null && stamp.epoch == epoch && SystemClock.elapsedRealtime() <= leaderUntil) {
            val hid = when (c) {
                in 'a'..'z' -> 4 + (c - 'a')
                in 'A'..'Z' -> 4 + (c - 'A')
                in '1'..'9' -> 30 + (c - '1')
                '0' -> 39
                ' ' -> 44
                '?' -> 56
                else -> 0
            }
            if (hid != 0) {
                val shift = if (c in 'A'..'Z' || c == '?') 1 else 0
                client.key(hid, shift, stamp, text.toByteArray(Charsets.UTF_8))
                return
            }
        }
        val letter = c?.lowercaseChar()
        when {
            text == "\n" || text == "\r" || text == "\r\n" -> key(40)
            text == "\b" -> key(42)
            text == "\t" -> key(43)
            ctrl && text == " " -> key(44)
            ctrl && letter != null && letter in 'a'..'z' -> key(4 + (letter - 'a'))
            else -> client.text(text.toByteArray(Charsets.UTF_8), stamp)
        }
    }

    override fun onKeyDown(code: Int, event: KeyEvent): Boolean {
        when (code) {
            KeyEvent.KEYCODE_DEL -> key(42)
            KeyEvent.KEYCODE_ENTER, KeyEvent.KEYCODE_NUMPAD_ENTER -> key(40)
            KeyEvent.KEYCODE_ESCAPE -> key(41)
            KeyEvent.KEYCODE_TAB -> key(43)
            KeyEvent.KEYCODE_DPAD_RIGHT -> key(79)
            KeyEvent.KEYCODE_DPAD_LEFT -> key(80)
            KeyEvent.KEYCODE_DPAD_DOWN -> key(81)
            KeyEvent.KEYCODE_DPAD_UP -> key(82)
            else -> {
                if (!event.isPrintingKey && code != KeyEvent.KEYCODE_SPACE) {
                    if (!KeyEvent.isModifierKey(code)) leaderEpoch = 0L
                    return super.onKeyDown(code, event)
                }
                if (event.isCtrlPressed && code in KeyEvent.KEYCODE_A..KeyEvent.KEYCODE_Z)
                    key(4 + code - KeyEvent.KEYCODE_A, 2)
                else if (code == KeyEvent.KEYCODE_SPACE && (event.isCtrlPressed || ctrl))
                    key(44, 2)
                else if (event.unicodeChar > 0) commit(String(Character.toChars(event.unicodeChar)))
                else leaderEpoch = 0L
            }
        }
        return true
    }

    private val config = ViewConfiguration.get(context)
    private val scroller = OverScroller(context)
    private val velocity = VelocityTracker.obtain()
    private val ids = IntArray(3)
    @Volatile private var gesture: Gesture? = null

    private inner class Gesture(target: Fit) :
        ViewerGesture(target, viewport.cursor, density, config.scaledTouchSlop), Runnable {
        override fun pointer(point: Cursor, action: Int, button: Int): Boolean {
            if (trackpadMode && viewport.cursor != point) viewport = viewport.copy(cursor = point)
            return client.pointer(target.x(point.x), target.y(point.y), button, action, mods, target.stamp)
        }

        override fun scroll(point: Cursor, dx: Float, dy: Float, stops: Int) {
            client.scroll(dx, dy, mods, stops, target.x(point.x), target.y(point.y), target.stamp)
        }

        override fun transform(zoom: Zoom) {
            if (viewport.zoom != zoom) viewport = viewport.copy(zoom = zoom)
        }

        override fun switchTab(suffix: Char) = swipeTab(suffix, target.stamp)

        fun fling(vx: Int, vy: Int) {
            if (!trackpadMode && target.zoom.factor > 1f) {
                val (x, y) = target.panLimit
                val (_, px, py) = viewport.zoom
                scroller.fling(0, 0, vx, vy, (-x - px).roundToInt(), (x - px).roundToInt(),
                    (-y - py).roundToInt(), (y - py).roundToInt())
            } else {
                scroller.fling(0, 0, vx, vy, Int.MIN_VALUE, Int.MAX_VALUE, Int.MIN_VALUE, Int.MAX_VALUE)
            }
            postOnAnimation(this)
        }

        override fun run() {
            if (gesture !== this) return
            if (!target.matches(fit) || !scroller.computeScrollOffset()) return cancelGesture()
            frame(scroller.currX, scroller.currY, scroller.isFinished)
            if (flinging) postOnAnimation(this) else cancelGesture()
        }
    }

    private val longPress = Runnable {
        val active = gesture ?: return@Runnable
        if (!active.target.matches(fit)) cancelGesture()
        else if (active.arm()) performHapticFeedback(HapticFeedbackConstants.LONG_PRESS)
    }

    fun cancelGesture() {
        val active = gesture ?: return
        gesture = null
        removeCallbacks(longPress)
        removeCallbacks(active)
        scroller.forceFinished(true)
        velocity.clear()
        // Desktop releases keep the initiating stamp. A standalone resize keeps the same root.
        active.cancel(active.target.stamp != null || active.target.root == fit?.root)
    }

    override fun performClick(): Boolean {
        super.performClick()
        return true
    }

    override fun onTouchEvent(event: MotionEvent): Boolean {
        val action = event.actionMasked
        if (action == MotionEvent.ACTION_DOWN) {
            cancelGesture()
            leaderEpoch = 0L
            val target = fit ?: return false
            if (!trackpadMode && !target.contains(event.x, event.y)) return false
            requestFocus()
            gesture = Gesture(target)
            postDelayed(longPress, ViewConfiguration.getLongPressTimeout().toLong())
        }
        val active = gesture ?: return true
        val down = action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_POINTER_DOWN
        val up = action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_POINTER_UP
        if (!active.target.matches(fit) || action == MotionEvent.ACTION_CANCEL ||
            event.flags and MotionEvent.FLAG_CANCELED != 0 || event.pointerCount > ids.size) {
            cancelGesture()
            return true
        }
        if (active.flinging) {
            if (down) cancelGesture()
            return true
        }
        if (event.pointerCount != active.fingers + (if (down) 1 else 0)) {
            cancelGesture()
            return true
        }
        if (down) {
            if (active.fingers > 0) removeCallbacks(longPress)
            ids[active.fingers] = event.getPointerId(event.actionIndex)
            velocity.clear()
        }
        val indices = IntArray(event.pointerCount) { event.findPointerIndex(ids[it]) }
        if (indices.any { it < 0 }) {
            cancelGesture()
            return true
        }
        for (sample in 0..event.historySize) {
            val current = sample == event.historySize
            val center = active.update(List(indices.size) {
                val i = indices[it]
                if (current) Cursor(event.getX(i), event.getY(i))
                else Cursor(event.getHistoricalX(i, sample), event.getHistoricalY(i, sample))
            })
            // Track the centroid, including the final sample before either finger lifts.
            val time = if (current) event.eventTime else event.getHistoricalEventTime(sample)
            val motion = MotionEvent.obtain(event.downTime, time,
                if (down) MotionEvent.ACTION_DOWN else MotionEvent.ACTION_MOVE, center.x, center.y, 0)
            velocity.addMovement(motion)
            motion.recycle()
        }
        if (up) {
            removeCallbacks(longPress)
            velocity.computeCurrentVelocity(1000, config.scaledMaximumFlingVelocity.toFloat())
            val vx = velocity.xVelocity
            val vy = velocity.yVelocity
            val inTime = event.eventTime - event.downTime <= ViewConfiguration.getTapTimeout()
            val click = active.leftTap
            if (active.release(inTime, hypot(vx, vy), config.scaledMinimumFlingVelocity)) {
                active.fling(vx.roundToInt(), vy.roundToInt())
            } else cancelGesture()
            if (click) performClick()
        }
        return true
    }
}

internal class Fit(val output: Output, private val w: Int, private val h: Int,
                   val zoom: Zoom = Zoom(), val stamp: DesktopStamp? = null, val root: Int = 0) {
    private val width = output.pixelWidth.toFloat()
    private val height = output.pixelHeight.toFloat()
    val scale = min(width / w, height / h) * zoom.factor
    private fun clampPan(pan: Float, offset: Float): Float {
        val limit = (-offset).coerceAtLeast(0f)
        return pan.coerceIn(-limit, limit)
    }

    private val offsetX = (width - w * scale) / 2
    private val offsetY = (height - h * scale) / 2
    val panLimit get() = Cursor((-offsetX).coerceAtLeast(0f), (-offsetY).coerceAtLeast(0f))
    val left = offsetX + clampPan(zoom.panX, offsetX)
    val top = offsetY + clampPan(zoom.panY, offsetY)

    fun matches(other: Fit?) = other != null && output === other.output && stamp == other.stamp &&
        root == other.root && w == other.w && h == other.h

    fun contains(x: Float, y: Float) = x >= left && y >= top && x < left + w * scale && y < top + h * scale
    fun x(value: Float) = ((value - left) / scale).coerceIn(0f, w - 1f)
    fun y(value: Float) = ((value - top) / scale).coerceIn(0f, h - 1f)

    fun clamp(cursor: Cursor): Cursor {
        fun axis(value: Float, origin: Float, end: Float, limit: Float): Float {
            val low = origin.coerceAtLeast(0f)
            return value.coerceIn(low, (min(limit, end) - 1f).coerceAtLeast(low))
        }
        return Cursor(axis(cursor.x, left, left + w * scale, width),
            axis(cursor.y, top, top + h * scale, height))
    }

    fun withZoom(value: Zoom) = if (zoom == value) this else Fit(output, w, h, value, stamp, root)

    fun pan(current: Zoom, dx: Float, dy: Float) = Zoom(current.factor,
        clampPan(current.panX + dx, offsetX), clampPan(current.panY + dy, offsetY))

    fun zoomAt(start: Cursor, center: Cursor, ratio: Float): Zoom {
        val factor = (zoom.factor * ratio).coerceIn(1f, 4f)
        val change = factor / zoom.factor
        fun pan(origin: Float, size: Float, extent: Int, from: Float, to: Float): Float {
            val offset = (size - extent * scale * change) / 2
            return clampPan(to - (from - origin) * change - offset, offset)
        }
        return Zoom(factor, pan(left, width, w, start.x, center.x),
            pan(top, height, h, start.y, center.y))
    }
}

// Only the connection worker reads or mutates retained surfaces.
internal class Scene {
    private data class Embed(val child: Int, val x: Float, val y: Float, val w: Float, val h: Float, val z: Short)

    private class Layer(val width: Int, val height: Int) {
        var tree = 0
        var raster: Bitmap? = null
        var pending: Bitmap? = null
        var commands = listOf<ByteArray>()
        var staged = mutableListOf<ByteArray>()
        var commandBytes = 0
        var stagedBytes = 0
        val children = mutableListOf<Embed>()
        var drawing = false

        fun recycle() {
            raster?.recycle()
            pending?.recycle()
        }
    }

    private val layers = mutableMapOf<Int, Layer>()
    private var desktop: DesktopScene? = null
    val desktopStamp: DesktopStamp? get() = desktop?.stamp
    val desktopHasLayers get() = desktop?.placements?.isNotEmpty() == true
    fun hasDesktopStream(id: Int) = desktop != null && id in layers

    var root = 0
        private set
    var dirty = true
        private set

    fun applyDesktop(payload: ByteArray) {
        val next = DesktopScene(payload, desktopStamp)
        layers.entries.removeAll { (id, layer) ->
            val node = next.nodes[id]
            val discard = node == null || node.generation != desktop?.nodes?.get(id)?.generation ||
                node.width != layer.width || node.height != layer.height
            if (discard) layer.recycle() else layer.children.clear()
            discard
        }
        for (node in next.nodes.values) {
            val layer = layers.getOrPut(node.id) { Layer(node.width, node.height) }
            layer.tree = node.tree
            if (node.parent != 0) {
                val r = node.rect
                layers.getValue(node.parent).children.add(
                    Embed(node.id, r.x.toFloat(), r.y.toFloat(), r.w.toFloat(), r.h.toFloat(), 0))
            }
        }
        root = 0
        desktop = next
        dirty = true
    }

    fun configure(id: Int, width: Int, height: Int, root: Boolean) {
        require(id != 0 && width in 1..16384 && height in 1..16384)
        val old = layers[id]
        if (old == null || width != old.width || height != old.height) {
            require(old != null || layers.size < 128)
            val layer = Layer(width, height)
            if (old != null) {
                layer.commands = old.commands
                layer.commandBytes = old.commandBytes
                layer.children.addAll(old.children)
                old.recycle()
            }
            layers[id] = layer
        }
        if (root) this.root = id
        dirty = true
    }

    fun clear() {
        layers.values.forEach { it.recycle() }
        layers.clear()
        desktop = null
        root = 0
    }

    fun destroy(id: Int) {
        layers.remove(id)?.recycle()
        layers.values.forEach { it.children.removeAll { child -> child.child == id } }
        if (root == id) root = 0
        dirty = true
    }

    private fun layer(id: Int) = requireNotNull(layers[id])

    private fun reserve(bytes: Int) {
        val retained = layers.values.sumOf { layer ->
            (layer.raster?.byteCount ?: 0) + (layer.pending?.byteCount ?: 0) +
                layer.commandBytes + layer.stagedBytes
        }
        require(bytes <= 96 * 1024 * 1024 - retained)
    }

    fun stage(id: Int, payload: ByteArray) {
        val layer = layer(id)
        require(payload.wire().int == payload.size - 4)
        require(layer.staged.size < 1024 && payload.size <= 16 * 1024 * 1024 - layer.stagedBytes)
        reserve(payload.size)
        layer.staged.add(payload)
        layer.stagedBytes += payload.size
    }

    fun tile(id: Int, x: Int, y: Int, width: Int, height: Int, argb: IntArray) {
        val layer = layer(id)
        require(width in 1..layer.width && height in 1..layer.height && argb.size == width * height)
        require(x in 0..layer.width - width && y in 0..layer.height - height)
        val target = layer.pending ?: run {
            reserve(layer.width * layer.height * 4)
            val previous = layer.raster
            val bitmap = if (previous != null) checkNotNull(previous.copy(Bitmap.Config.ARGB_8888, true))
                else Bitmap.createBitmap(layer.width, layer.height, Bitmap.Config.ARGB_8888)
            layer.pending = bitmap
            bitmap
        }
        target.setPixels(argb, 0, width, x, y, width, height)
    }

    fun commit(id: Int) {
        val layer = layer(id)
        if (layer.staged.isNotEmpty()) {
            layer.commands = layer.staged
            layer.commandBytes = layer.stagedBytes
            layer.staged = mutableListOf()
            layer.stagedBytes = 0
        }
        layer.pending?.let {
            layer.raster?.recycle()
            layer.raster = it
            layer.pending = null
        }
        dirty = true
    }

    fun remove(parent: Int, child: Int) {
        layers[parent]?.children?.removeAll { it.child == child }
        dirty = true
    }

    fun embed(parent: Int, payload: ByteArray) {
        val b = payload.wire()
        val e = Embed(b.int, b.int.toFloat(), b.int.toFloat(), b.uint(), b.uint(), b.short)
        require(!b.hasRemaining() && e.child != 0 && e.child != parent && e.w > 0 && e.h > 0)
        val children = layer(parent).children
        remove(parent, e.child)
        require(children.size < 128)
        children.add(e)
        children.sortWith(compareBy({ it.z }, { it.child.toUInt() }))
    }

    private val paint by lazy {
        Paint(Paint.ANTI_ALIAS_FLAG or Paint.FILTER_BITMAP_FLAG).apply { typeface = Typeface.MONOSPACE }
    }
    private var visits = 0
    private var budget = 0

    fun render(canvas: Canvas, frame: ViewerSurface.Viewport): Fit? {
        dirty = false
        val output = frame.output ?: return null
        val scene = desktop
        val base = layers[root]
        val fit = when {
            scene != null -> Fit(output, scene.width, scene.height, frame.zoom, scene.stamp)
            base != null -> Fit(output, base.width, base.height, frame.zoom, root = root)
            else -> return null
        }
        val save = canvas.save()
        canvas.translate(fit.left, fit.top)
        canvas.scale(fit.scale, fit.scale)
        visits = 0
        budget = 32 * 1024 * 1024
        if (base != null) draw(canvas, base, 0)
        for (placement in scene?.placements.orEmpty()) {
            val saved = canvas.save()
            val clip = placement.visible
            if (canvas.clipRect(clip.x, clip.y, clip.x + clip.w, clip.y + clip.h)) {
                val layer = layers.getValue(placement.root)
                val dst = placement.content
                canvas.translate(dst.x.toFloat(), dst.y.toFloat())
                canvas.scale(dst.w.toFloat() / layer.width, dst.h.toFloat() / layer.height)
                draw(canvas, layer, 0)
            }
            canvas.restoreToCount(saved)
        }
        canvas.restoreToCount(save)
        return fit
    }

    private fun draw(c: Canvas, layer: Layer, depth: Int) {
        if (layer.drawing) return
        require(depth < DesktopScene.MAX_DEPTH && ++visits <= 4096)
        if (!c.clipRect(0, 0, layer.width, layer.height)) return
        layer.drawing = true
        layer.raster?.let {
            paint.alpha = 255
            c.drawBitmap(it, 0f, 0f, paint)
        }
        budget -= layer.commandBytes
        require(budget >= 0)
        for (payload in layer.commands)
            if (payload.size > 4) commands(c, payload.wire(), depth, layer.tree)
        for (e in layer.children) {
            val child = layers[e.child] ?: continue
            val save = c.save()
            c.translate(e.x, e.y)
            c.scale(e.w / child.width, e.h / child.height)
            draw(c, child, depth + 1)
            c.restoreToCount(save)
        }
        layer.drawing = false
    }

    // The JNI iterator already checked body lengths, UTF-8 and clip balance.
    private fun commands(c: Canvas, b: ByteBuffer, depth: Int, tree: Int) {
        b.position(4)
        while (b.hasRemaining()) {
            val opcode = b.u16()
            val length = b.int
            val end = b.position() + length
            when (opcode) {
                1 -> {
                    val rect = b.rect()
                    paint.color = b.color()
                    c.drawRect(rect, paint)
                }
                2 -> {
                    val rect = b.rect()
                    val radius = b.float.coerceAtLeast(0f)
                    paint.color = b.color()
                    c.drawRoundRect(rect, radius, radius, paint)
                }
                3 -> {
                    val x1 = b.float
                    val y1 = b.float
                    val x2 = b.float
                    val y2 = b.float
                    paint.strokeWidth = b.float
                    paint.color = b.color()
                    c.drawLine(x1, y1, x2, y2, paint)
                }
                4 -> grid(c, b)
                5 -> {
                    val x = b.float
                    val y = b.float
                    b.int // font_id, use the platform monospace font
                    paint.textSize = b.float.takeIf { it >= 1 } ?: 16f
                    paint.color = b.color()
                    c.drawText(b.utf8(), x, y - paint.ascent(), paint)
                }
                6 -> {
                    val source = layers[b.int]
                    val sx = b.int
                    val sy = b.int
                    val dst = b.rect()
                    if (source != null && source.tree == tree) {
                        val save = c.save()
                        if (c.clipRect(dst)) {
                            c.translate(dst.left - sx, dst.top - sy)
                            draw(c, source, depth + 1)
                        }
                        c.restoreToCount(save)
                    }
                }
                7 -> {
                    c.save()
                    c.clipRect(b.rect())
                }
                8 -> c.restore()
                9 -> c.drawColor(b.color())
                else -> throw IllegalArgumentException()
            }
            require(b.position() == end)
        }
    }

    private fun grid(c: Canvas, b: ByteBuffer) {
        val left = b.int.toFloat()
        val top = b.int.toFloat()
        val w = b.u16().takeIf { it > 0 } ?: 10
        val h = b.u16().takeIf { it > 0 } ?: 20
        val bytes = b.int
        val end = b.position() + bytes
        paint.textSize = min(w / 0.6f, h / 1.2f).coerceIn(1f, 256f)
        val baseline = (h - paint.ascent() - paint.descent()) / 2
        while (b.position() < end) {
            val x = left + b.u16() * w.toFloat()
            val y = top + b.u16() * h.toFloat()
            val fg = b.color()
            paint.color = b.color()
            val style = b.u16()
            val text = b.utf8()
            c.drawRect(x, y, x + w, y + h, paint)
            paint.color = fg
            paint.isFakeBoldText = style and 1 != 0
            paint.textSkewX = if (style and 2 != 0) -0.25f else 0f
            if (text.isNotEmpty() && text != " ") c.drawText(text, x, y + baseline, paint)
            if (style and 4 != 0) c.drawRect(x, y + h - 2, x + w, y + h - 1, paint)
            if (style and 8 != 0) c.drawRect(x, y + h / 2, x + w, y + h / 2 + 1, paint)
        }
        paint.isFakeBoldText = false
        paint.textSkewX = 0f
    }
}

private fun ByteBuffer.u16() = short.toInt() and 0xffff
private fun ByteBuffer.uint() = int.toUInt().toFloat()
private fun ByteBuffer.color() = Integer.rotateRight(int, 8)
private fun ByteBuffer.rect(): RectF {
    val x = int.toFloat()
    val y = int.toFloat()
    return RectF(x, y, x + uint(), y + uint())
}
private fun ByteBuffer.utf8(): String {
    val length = int
    val text = String(array(), position(), length, Charsets.UTF_8)
    position(position() + length)
    return text
}
