package org.n2t.android

import java.nio.ByteBuffer
import java.nio.ByteOrder

internal fun ByteArray.wire(): ByteBuffer = ByteBuffer.wrap(this).order(ByteOrder.LITTLE_ENDIAN)

internal data class DesktopStamp(val revision: Long, val epoch: Long)

internal class DesktopScene(payload: ByteArray, previous: DesktopStamp?) {
    class Rect(val x: Int, val y: Int, val w: Int, val h: Int) {
        init { extent(w, h) }

        fun contains(other: Rect) = other.x >= x && other.y >= y &&
            other.x.toLong() + other.w <= x.toLong() + w &&
            other.y.toLong() + other.h <= y.toLong() + h
    }

    class Placement(val id: Int, val root: Int, val content: Rect, val visible: Rect)
    class Node(val id: Int, val generation: Long, val parent: Int, val rect: Rect,
               val width: Int, val height: Int, val tree: Int, val depth: Int)

    val stamp: DesktopStamp
    val width: Int
    val height: Int
    val placements: List<Placement>
    val nodes = linkedMapOf<Int, Node>()

    init {
        require(payload.size >= 36)
        val b = payload.wire()
        stamp = DesktopStamp(b.long, b.long)
        require(stamp.revision != 0L && stamp.epoch != 0L)
        if (previous != null) {
            require(stamp.revision.toULong() >= previous.revision.toULong())
            require(stamp.epoch.toULong() >= previous.epoch.toULong())
        }
        width = b.int
        height = b.int
        val output = Rect(0, 0, width, height)
        b.checkScale()

        val layerBytes = b.int
        require(layerBytes in 0..256 * 40 && layerBytes % 40 == 0 && layerBytes <= b.remaining() - 4)
        val ids = mutableSetOf<Int>()
        placements = List(layerBytes / 40) {
            val layer = Placement(b.int, b.int, b.rect(), b.rect())
            require(layer.id != 0 && ids.add(layer.id))
            require(output.contains(layer.visible) && layer.content.contains(layer.visible))
            layer
        }

        val nodeBytes = b.int
        require(nodeBytes == b.remaining() && nodeBytes <= 512 * 44 && nodeBytes % 44 == 0)
        repeat(nodeBytes / 44) {
            val id = b.int
            val generation = b.long
            val parent = b.int
            val rect = b.rect()
            val w = b.int
            val h = b.int
            extent(w, h)
            b.checkScale()
            require(id != 0 && id !in nodes && generation != 0L)
            val ancestor = if (parent == 0) {
                require(rect.x == 0 && rect.y == 0 && rect.w == w && rect.h == h)
                null
            } else requireNotNull(nodes[parent])
            val depth = (ancestor?.depth ?: -1) + 1
            require(depth < MAX_DEPTH)
            nodes[id] = Node(id, generation, parent, rect, w, h, ancestor?.tree ?: id, depth)
        }
        for (layer in placements) require(nodes[layer.root]?.parent == 0)
    }

    private fun ByteBuffer.rect() = Rect(int, int, int, int)
    private fun ByteBuffer.checkScale() {
        val scale = float
        require(scale.isFinite() && scale > 0)
    }

    companion object {
        const val MAX_DEPTH = 32

        private fun extent(w: Int, h: Int) {
            require(w in 1..16384 && h in 1..16384 && w * h <= 4096 * 4096)
        }
    }
}
