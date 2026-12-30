package org.n2t.android

import android.os.Handler
import android.os.Looper
import android.system.OsConstants
import java.io.Closeable
import java.io.File
import java.util.concurrent.ArrayBlockingQueue
import java.util.concurrent.atomic.AtomicReference
import kotlin.concurrent.thread

// The activity may normalize confirmed transport failures, never ambiguous SSH/security errors.
internal fun reconnectDelayMillis(attempt: Int, failure: String, previouslyConnected: Boolean): Long? =
    if (previouslyConnected && failure == "Connection lost" && attempt in 0..2) 1000L shl attempt else null

internal class NativeClient(
    private val viewer: ViewerSurface,
    private val status: (String, Boolean) -> Unit
) {
    data class SessionRow(val id: Long, val name: String, val clients: Long)
    class SecureConnectionException(message: String) : IllegalStateException(message)

    private class Sessions {
        val rows = linkedMapOf<Long, SessionRow>()

        // JNI supplies validated standard UTF-8, including four-byte code points.
        fun add(id: Long, name: ByteArray, clients: Long) {
            val row = SessionRow(id, String(name, Charsets.UTF_8), clients)
            check(rows.put(id, row) == null) { "Duplicate session ID in server reply" }
        }
    }

    private class Connection {
        @Volatile var cancelled = false
            private set
        private val ssh = AtomicReference<Closeable?>()

        fun open(profile: HostProfile, keyDirectory: File, managed: Boolean = false): Long {
            if (profile.sshUser == null) {
                check(!managed) { "A managed workspace requires SSH" }
                return nativeConnect(profile.host, profile.port, profile.pin, profile.psk)
            }

            val setup = SshTransport.Setup()
            ssh.set(setup)
            if (cancelled) setup.close()
            val transport = try {
                SshTransport.open(profile, keyDirectory, managed, setup)
            } catch (failure: SshTransport.HostKeyMismatchException) {
                throw failure
            } catch (failure: SshTransport.LoginException) {
                // Preserve "Cannot reach the SSH host..." separately from authentication failures.
                throw failure
            } catch (_: Exception) {
                error("Unable to connect over SSH. Check the host key and authorized key.")
            }
            val handle = try {
                nativeFromFd(transport.fd)
            } finally {
                // Cancellation can take the socket while JNI duplicates the fd.
                if (!ssh.compareAndSet(setup, transport)) transport.close()
            }
            check(handle != 0L) { "Unable to open the SSH stream" }
            return handle
        }

        fun readSessions(handle: Long): Map<Long, SessionRow> {
            if (cancelled) return emptyMap()
            nativeStart(handle, ssh.get() != null, null)
            val sessions = Sessions()
            repeat(100) {
                if (cancelled) return emptyMap()
                val rc = nativeReadSessions(handle, sessions, 100)
                check(rc >= 0) { "Unable to read the session list. Refresh and try again." }
                if (rc > 0) return sessions.rows
            }
            error("Timed out waiting for the session list. Refresh and try again.")
        }

        fun cancel(closeNow: Boolean = true) {
            cancelled = true
            if (closeNow) closeSsh()
        }

        fun drainSsh() {
            (ssh.get() as? SshTransport)?.drainUpload()
        }

        private fun closeSsh() {
            val transport = ssh.getAndSet(null) ?: return
            runCatching { transport.close() }
        }

        fun close(handle: Long) {
            if (handle != 0L) nativeClose(handle)
            closeSsh()
        }
    }

    companion object {
        private val main = Handler(Looper.getMainLooper())
        private const val STALE = "The selected session is no longer available. Refresh the list and choose again."

        @JvmStatic private external fun nativeConnect(host: String, port: Int, pin: String, psk: String): Long
        @JvmStatic private external fun nativeFromFd(fd: Int): Long
        @JvmStatic private external fun nativeStart(handle: Long, ssh: Boolean, desktop: NativeClient?)
        @JvmStatic private external fun nativeReadSessions(handle: Long, sessions: Sessions, timeoutMs: Int): Int
        @JvmStatic private external fun nativeClose(handle: Long)

        fun listSessions(profile: HostProfile, keyDirectory: File,
                         result: (Result<List<SessionRow>>) -> Unit): () -> Unit =
            listSessions(result) { open(profile, keyDirectory) }

        fun listSessions(host: String, port: Int, pin: String, psk: String,
                         result: (Result<List<SessionRow>>) -> Unit): () -> Unit =
            listSessions(result) { nativeConnect(host, port, pin, psk) }

        private fun listSessions(result: (Result<List<SessionRow>>) -> Unit,
                                 open: Connection.() -> Long): () -> Unit {
            val connection = Connection()
            thread(name = "n2t-sessions") {
                val reply = runCatching {
                    System.loadLibrary("n2t_android")
                    if (connection.cancelled) return@thread
                    var handle = 0L
                    try {
                        handle = connection.open()
                        connection.readSessions(handle).values.toList()
                    } finally {
                        connection.close(handle)
                    }
                }
                main.post { if (!connection.cancelled) result(reply) }
            }
            return { connection.cancel() }
        }
    }

    private external fun nativeAttach(handle: Long, sessionId: Long): Int
    private external fun nativeStep(handle: Long, timeoutMs: Int): Int
    private external fun nativeFlush(handle: Long, timeoutMs: Int): Int
    private external fun nativePointer(handle: Long, x: Float, y: Float, button: Int, action: Int, mods: Int,
                                       revision: Long, epoch: Long): Int
    private external fun nativeScroll(handle: Long, dx: Float, dy: Float, mods: Int, x: Float, y: Float,
                                      revision: Long, epoch: Long): Int
    private external fun nativeKey(handle: Long, hid: Int, action: Int, mods: Int, revision: Long, epoch: Long): Int
    private external fun nativeText(handle: Long, utf8: ByteArray, revision: Long, epoch: Long): Int
    private external fun nativeFocus(handle: Long, focused: Boolean, revision: Long, epoch: Long): Int
    private external fun nativeResize(handle: Long, width: Int, height: Int, scale: Float): Int

    private class RootSize(val width: Int, val height: Int)
    private class Input(val focused: Boolean, val gesture: Boolean, val send: (Long) -> Int)
    private val input = ArrayBlockingQueue<Input>(128)
    private val connection = Connection()
    private val stopped get() = connection.cancelled
    @Volatile private var writable = false
    @Volatile private var overflow = false
    private val scene = Scene()
    private var desktop = false
    private var desktopError: String? = null
    private var readOnly = false
    private var gestures = false
    private var rootSize = RootSize(0, 0)
    @Volatile private var paintedSize = rootSize
    private var pressedButton = 0
    private var scrolling = false
    private var title = ""
    private var synced: ViewerSurface.Viewport? = null

    fun connectDesktop(profile: HostProfile, keyDirectory: File) =
        connect(null, null) { open(profile, keyDirectory, managed = true) }

    fun connect(profile: HostProfile, keyDirectory: File, session: SessionRow) =
        connect(session.id, session.name) { open(profile, keyDirectory) }

    fun connect(host: String, port: Int, pin: String, psk: String, sessionId: Long) =
        connect(sessionId, null) { nativeConnect(host, port, pin, psk) }

    fun connect(host: String, port: Int, pin: String, psk: String, session: SessionRow) =
        connect(session.id, session.name) { nativeConnect(host, port, pin, psk) }

    private fun connect(sessionId: Long?, expectedName: String?, open: Connection.() -> Long) {
        desktop = sessionId == null
        thread(name = "n2t-viewer") {
            var handle = 0L
            var attached = false
            var error = "Connection lost"
            try {
                System.loadLibrary("n2t_android")
                if (stopped) return@thread
                handle = connection.open()
                if (stopped) return@thread
                if (sessionId == null) {
                    nativeStart(handle, true, this)
                } else {
                    val session = connection.readSessions(handle)[sessionId]
                    if (stopped) return@thread
                    check(session != null && (expectedName == null || session.name == expectedName)) { STALE }
                    check(nativeAttach(handle, sessionId) == 0) { "Unable to attach to the session" }
                }
                attached = true
                var shown: ViewerSurface.Viewport? = null
                var presented: DesktopStamp? = null
                var focused: Boolean? = null
                // Dialog controls can queue input just before the desktop regains focus.
                fun canSend() = writable && (!desktop || focused == true)
                var lastStatus = ""
                while (!stopped && !overflow) {
                    // The first size report triggers the initial scene, even for an empty workspace.
                    if (desktop) syncSize(handle, viewer.viewport)
                    val result = nativeStep(handle, if (input.isEmpty() || !canSend()) 12 else 0)
                    if (result < 0) {
                        if (desktop) {
                            if (result == -OsConstants.ECANCELED) error = "Disconnected"
                        } else if (scene.root == 0) error = when (result) {
                            -OsConstants.ENOENT -> STALE
                            -OsConstants.EACCES -> "Access to the session was denied. Refresh the list and choose again."
                            -OsConstants.EBUSY -> "The session is busy. Refresh the list and try again."
                            else -> "Unable to attach to the session. Refresh the list and try again."
                        }
                        return@thread
                    }
                    if (stopped) break
                    val viewport = viewer.viewport
                    if (viewport.ready && (scene.dirty || shown !== viewport) && viewer.present(scene, viewport)) {
                        shown = viewport
                        if (!desktop) paintedSize = rootSize
                        // Surface teardown clears the fit, but blur still needs the last painted stamp.
                        presented = viewer.presentedDesktop ?: presented
                    }
                    if (desktop && presented != null) {
                        val hasFocus = viewer.viewport.let { it.ready && it.focused }
                        if (focused != hasFocus) {
                            // Leave dialog commands queued while blurred for the next focus gain.
                            if (focused == true) drainInput(handle, input.indexOfLast { it.focused } + 1)
                            check(nativeFocus(handle, hasFocus, presented.revision, presented.epoch) >= 0)
                            focused = hasFocus
                        }
                        writable = true
                    } else if (scene.root != 0 && !readOnly) {
                        if (synced?.focused != viewport.focused) {
                            if (synced?.focused == true) drainInput(handle, input.size)
                            check(nativeFocus(handle, viewport.focused, 0, 0) >= 0)
                        }
                        syncSize(handle, viewport)
                        writable = true
                    }
                    if (canSend()) drainInput(handle, 32)
                    val label = when {
                        desktop -> desktopError ?: when {
                            scene.desktopStamp == null -> "Waiting for workspace…"
                            !scene.desktopHasLayers -> "Workspace is empty"
                            else -> "Connected"
                        }
                        scene.root == 0 -> "Waiting for session…"
                        readOnly -> "Read only · " + title.ifBlank { "n2t" }
                        else -> title.ifBlank { "Connected" }
                    }
                    if (lastStatus != label) {
                        main.post { if (!stopped) status(label, false) }
                        lastStatus = label
                    }
                }
                if (overflow) error = "Input queue full"
                if (stopped && writable && !overflow) {
                    if (canSend()) drainInput(handle, input.size)
                    // Best effort before close. A step can return early on incoming frames.
                    if (nativeFlush(handle, 50) == 0) connection.drainSsh()
                }
            } catch (_: UnsatisfiedLinkError) {
                error = "Native viewer unavailable"
            } catch (failure: IllegalStateException) {
                if (!attached) error = failure.message ?: "Unable to connect"
            } catch (_: IllegalArgumentException) {
                error = "Invalid or oversized display data"
            } catch (_: RuntimeException) {
                error = "Unable to display the session"
            } catch (_: OutOfMemoryError) {
                error = "Not enough memory to display the session"
            } finally {
                resetInput()
                connection.close(handle)
                scene.clear()
                main.post { status(if (stopped) "Disconnected" else error, true) }
            }
        }
    }

    // Interrupt setup immediately. A writable viewer owns the final drain and close.
    fun stop() = connection.cancel(closeNow = !writable)

    private fun drainInput(handle: Long, limit: Int) {
        repeat(limit) {
            val event = input.poll() ?: return
            if (!stopped || event.gesture) check(event.send(handle) >= 0)
        }
    }

    private fun syncSize(handle: Long, viewport: ViewerSurface.Viewport) {
        // Local redraws share an output. A recreated surface may have the same logical dimensions.
        val size = viewport.output
        if (size != null && size !== synced?.output)
            check(nativeResize(handle, size.width, size.height, size.scale) >= 0)
        synced = viewport
    }

    private inline fun enqueue(stamp: DesktopStamp? = viewer.presentedDesktop, move: Boolean = false,
                               gesture: Boolean = false,
                               crossinline send: (Long, Long, Long) -> Int): Boolean {
        if (!writable || stopped || (desktop && stamp == null)) return false
        val queued = input.offer(Input(viewer.viewport.focused, gesture) {
            send(it, stamp?.revision ?: 0L, stamp?.epoch ?: 0L)
        })
        if (!queued && !move) overflow = true
        return queued
    }

    fun pointer(x: Float, y: Float, button: Int, action: Int, mods: Int,
                stamp: DesktopStamp? = viewer.presentedDesktop): Boolean {
        val size = paintedSize
        return enqueue(stamp, action == 0, gesture = true) { handle, revision, epoch ->
            if (desktop) return@enqueue nativePointer(handle, x, y, button, action, mods, revision, epoch)
            if (action != 2 && size !== rootSize) return@enqueue 0
            when (action) {
                0 -> if (button != 0 && pressedButton != button) return@enqueue 0
                1 -> pressedButton = button
                2 -> {
                    if (pressedButton == 0 || pressedButton != button) return@enqueue 0
                    pressedButton = 0
                }
            }
            // A cancellation can still carry the old fit's coordinates after a shrink.
            nativePointer(handle, x.coerceIn(0f, rootSize.width - 1f), y.coerceIn(0f, rootSize.height - 1f),
                button, action, mods, 0, 0)
        }
    }

    fun scroll(dx: Float, dy: Float, mods: Int, stops: Int = 0, x: Float = 0f, y: Float = 0f,
               stamp: DesktopStamp? = viewer.presentedDesktop): Boolean {
        val size = paintedSize
        return enqueue(stamp, gesture = true) { handle, revision, epoch ->
            if (!gestures && stops != 0) return@enqueue 0
            if (!desktop) {
                if (stops == 0 && size !== rootSize) return@enqueue 0
                if (stops != 0 && !scrolling) return@enqueue 0
                scrolling = stops == 0
            }
            nativeScroll(handle, dx, dy, if (gestures) mods or 16 or stops else mods, x, y, revision, epoch)
        }
    }

    fun key(hid: Int, mods: Int, stamp: DesktopStamp?, text: ByteArray? = null) =
        enqueue(stamp) { handle, revision, epoch ->
            sendKey(handle, revision, epoch, hid, mods, text)
        }

    fun tabCommand(stamp: DesktopStamp, suffix: Char) = enqueue(stamp) { handle, revision, epoch ->
        val leader = sendKey(handle, revision, epoch, 44, 2)
        if (leader < 0) leader
        else if (suffix == 'p') sendKey(handle, revision, epoch, 43, 1)
        else if (suffix == 'n') sendKey(handle, revision, epoch, 43, 0)
        else sendKey(handle, revision, epoch, 4 + (suffix - 'a'), 0, byteArrayOf(suffix.code.toByte()))
    }

    private fun sendKey(handle: Long, revision: Long, epoch: Long, hid: Int, mods: Int,
                        text: ByteArray? = null): Int {
        val press = nativeKey(handle, hid, 1, mods, revision, epoch)
        if (press < 0) return press
        // The router pairs a commit with the preceding press, including unbound shortcuts.
        val commit = if (text == null) 0 else nativeText(handle, text, revision, epoch)
        val release = nativeKey(handle, hid, 0, mods, revision, epoch)
        return if (commit < 0) commit else release
    }

    fun text(bytes: ByteArray, stamp: DesktopStamp?) = enqueue(stamp) { handle, revision, epoch ->
        // JNI rejects oversized commits before sending. Never split a paste or disconnect over it.
        val result = nativeText(handle, bytes, revision, epoch)
        if (result == -OsConstants.EMSGSIZE) 0 else result
    }

    private fun resetInput() {
        writable = false
        input.clear()
        pressedButton = 0
        scrolling = false
        synced = null
    }

    // JNI calls these synchronously inside nativeStep, on the handle's sole owner.
    private fun onDesktopScene(id: Int, payload: ByteArray) {
        require(id == 0)
        scene.applyDesktop(payload)
        desktopError = null
    }

    private fun hasDesktopStream(id: Int) = scene.hasDesktopStream(id)

    private fun onDesktopError(code: Int) {
        desktopError = if (code == -OsConstants.EACCES) "Workspace request denied"
            else "Workspace request rejected ($code)"
    }

    private fun onConfigure(id: Int, width: Int, height: Int, scale: Float, root: Boolean) {
        require(scale.isFinite() && scale > 0)
        if (root) {
            if (scene.root != id) {
                resetInput()
                title = ""
            }
            // Identity distinguishes a resize back to the same dimensions before the next drain.
            if (scene.root != id || width != rootSize.width || height != rootSize.height)
                rootSize = RootSize(width, height)
        }
        scene.configure(id, width, height, root)
    }

    private fun onDraw(id: Int, payload: ByteArray) = scene.stage(id, payload)
    private fun onRaster(id: Int, x: Int, y: Int, width: Int, height: Int, argb: IntArray) =
        scene.tile(id, x, y, width, height, argb)
    private fun onEmbed(parent: Int, payload: ByteArray) = scene.embed(parent, payload)
    private fun onRemove(parent: Int, child: Int) = scene.remove(parent, child)
    private fun onDestroy(id: Int) {
        if (id == scene.root) resetInput()
        scene.destroy(id)
    }
    private fun onCommit(id: Int) = scene.commit(id)
    private fun onTitle(id: Int, utf8: ByteArray) {
        if (id == scene.root) title = String(utf8, 0, minOf(256, utf8.size), Charsets.UTF_8)
    }
    private fun onReadOnly(readOnly: Boolean) {
        this.readOnly = readOnly
        resetInput()
    }
    private fun onCapabilities(scrollGestures: Boolean) { gestures = scrollGestures }
}
