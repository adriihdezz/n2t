package org.n2t.android

import java.util.Locale
import java.util.WeakHashMap

// Only inspect JNI-validated DRAW_LISTs. The benchmark writes its ASCII token at (0, 0).
internal fun List<ByteArray>.containsTypingMarker(expected: String): Boolean {
    if (!BuildConfig.DEBUG || expected.isEmpty()) return false
    val matches = BooleanArray(expected.length)
    for (payload in this) {
        val b = payload.wire()
        b.position(4)
        while (b.hasRemaining()) {
            val opcode = b.short.toInt()
            val length = b.int
            val end = b.position() + length
            when (opcode) {
                4 -> { // CELL_GRID_DELTA
                    b.position(b.position() + 16) // origin, cell extent and byte count
                    while (b.position() < end) {
                        val col = b.short.toInt() and 0xffff
                        val row = b.short.toInt()
                        b.position(b.position() + 10) // foreground, background and style
                        val bytes = b.int
                        if (row == 0 && col < matches.size)
                            matches[col] = bytes == 1 && b.get(b.position()).toInt() == expected[col].code
                        b.position(b.position() + bytes)
                    }
                }
                9 -> matches.fill(false) // CLEAR
            }
            b.position(end)
        }
    }
    return matches.all { it }
}

// One fixture input at a time. Only the connection worker advances an armed probe.
internal class TypingProbe(private val marker: Int, private val expected: String,
                          private val observer: (String, Int, Long) -> Unit) {
    private val armed = System.nanoTime()
    private var sent = false
    private var flushed = false
    var received = 0L
    private class Draw(val receive: Long, val draw: Long)
    private val draws = WeakHashMap<ByteArray, Draw>()
    private var matched = 0
    private var posted = false

    fun sent(start: Long, dequeued: Long, now: Long) {
        if (sent || start < armed) return
        sent = true
        observer("enqueue", marker, start)
        observer("dequeue", marker, dequeued)
        observer("sent", marker, now)
    }

    fun flushed(now: Long) {
        if (!sent || flushed) return
        flushed = true
        observer("flush", marker, now)
    }

    fun drawn(payload: ByteArray) {
        if (flushed) draws[payload] = Draw(received, System.nanoTime())
    }

    fun committed(id: Int, commands: List<ByteArray>, now: Long) {
        // An empty commit may reuse the previous list. Only newly received commands count.
        val first = commands.firstOrNull() ?: return
        val draw = draws.remove(first) ?: return
        if (!commands.containsTypingMarker(expected)) return
        if (matched != 0) {
            observer("duplicate", marker, now)
            return
        }
        matched = id
        observer("receive", marker, draw.receive)
        observer("draw", marker, draw.draw)
        observer("commit", marker, now)
    }

    fun presenting(scene: Scene): Boolean {
        if (matched == 0 || posted || !scene.committedCommands(matched).containsTypingMarker(expected))
            return false
        observer("present", marker, System.nanoTime())
        return true
    }

    fun posted(scene: Scene, now: Long) {
        if (!scene.wasRendered(matched)) return
        posted = true
        observer("post", marker, now)
    }
}

// The protocol doesn't correlate frames with input. Measure the next commit after
// a successful local flush, and only count it as posted after unlockCanvasAndPost.
internal class TypingTimings {
    private companion object {
        const val CAPACITY = 128
        const val WINDOW_NS = 5_000_000_000L
    }

    private class Stage(val label: String) {
        private val times = LongArray(CAPACITY)
        private var next = 0
        private var size = 0

        fun add(ns: Long) {
            if (ns < 0) return
            times[next] = ns
            next = (next + 1) % CAPACITY
            if (size < CAPACITY) size++
        }

        fun summary(): String? {
            if (size == 0) return null
            val sorted = times.copyOf(size).apply { sort() }
            fun percentile(p: Int) = sorted[(size * p - 1) / 100] / 1e6
            return String.format(Locale.ROOT, "- %s (n=%d) avg %.2f, p50 %.2f, p95 %.2f, p99 %.2f ms",
                label, size, sorted.average() / 1e6, percentile(50), percentile(95), percentile(99))
        }
    }

    private val queue = Stage("Input queue")
    private val send = Stage("Native enqueue")
    private val flush = Stage("Local flush")
    private val frame = Stage("Flush to next commit")
    private val post = Stage("Commit to surface post")
    private val total = Stage("Input to next frame post (estimate)")
    private val rtt = Stage("Protocol RTT")
    private class Sample(val start: Long, val sent: Long) {
        var flushed: Long? = null
        var committed: Long? = null
    }
    private val pending = ArrayDeque<Sample>()
    private var nonce = 0L
    private var lastProbe: Long? = null
    private var awaitingPong = false
    @Volatile var correlated: TypingProbe? = null

    @Synchronized fun sent(start: Long, dequeued: Long, sent: Long) {
        queue.add(dequeued - start)
        send.add(sent - dequeued)
        if (pending.size == CAPACITY) pending.removeFirst()
        pending.addLast(Sample(start, sent))
        if (BuildConfig.DEBUG) correlated?.sent(start, dequeued, sent)
    }

    @Synchronized fun flushed(now: Long) {
        if (BuildConfig.DEBUG) correlated?.flushed(now)
        for (sample in pending) if (sample.flushed == null) {
            flush.add(now - sample.sent)
            sample.flushed = now
        }
    }

    @Synchronized fun committed(now: Long) {
        while (pending.isNotEmpty() && now - pending.first().start > WINDOW_NS) pending.removeFirst()
        for (sample in pending) {
            val flushed = sample.flushed ?: break
            if (sample.committed == null) {
                frame.add(now - flushed)
                sample.committed = now
            }
        }
    }

    @Synchronized fun posted(now: Long) {
        while (pending.isNotEmpty()) {
            val sample = pending.first()
            val commit = sample.committed ?: break
            pending.removeFirst()
            if (now - sample.start <= WINDOW_NS) {
                post.add(now - commit)
                total.add(now - sample.start)
            }
        }
    }

    @Synchronized fun cancelPending() {
        pending.clear()
        correlated = null
    }

    // Probe on active turns only. Never put a timestamp or input data on the wire.
    fun probe(now: Long): Long? {
        lastProbe?.let { if (now - it < WINDOW_NS) return null }
        lastProbe = now
        awaitingPong = true
        return ++nonce
    }

    @Synchronized fun pong(reply: Long, now: Long) {
        if (!awaitingPong || reply != nonce) return
        awaitingPong = false
        rtt.add(now - checkNotNull(lastProbe))
    }

    @Synchronized fun summary(): String? =
        listOf(queue, send, flush, frame, post, total, rtt).mapNotNull { it.summary() }
            .joinToString("\n").ifEmpty { null }
}
