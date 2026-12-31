package org.n2t.android

import java.nio.ByteBuffer
import java.nio.ByteOrder
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertThrows
import org.junit.Assert.assertTrue
import org.junit.Test

class DesktopSceneTest {
    @Test fun gridTextConsumesExactlyOneLengthPrefixedGrapheme() {
        val cells = listOf("", " ", "A", "~", "é", "e\u0301", "界", "👩‍💻", "Z")
        val b = ByteArray(128).wire()
        for (cell in cells) {
            val bytes = cell.toByteArray()
            b.putInt(bytes.size).put(bytes)
        }
        b.flip()
        assertEquals(cells, cells.map { b.utf8() })
        assertFalse(b.hasRemaining())
    }

    private fun scene(revision: Long = 7, epoch: Long = 3, empty: Boolean = false,
                      edit: ByteBuffer.() -> Unit = {}): ByteArray {
        val b = ByteBuffer.allocate(if (empty) 36 else 36 + 2 * 40 + 4 * 44).order(ByteOrder.LITTLE_ENDIAN)
        fun ints(vararg values: Int) = values.forEach { b.putInt(it) }
        fun node(id: Int, parent: Int, x: Int = 0, y: Int = 0, size: Int = 20) {
            b.putInt(id).putLong(5)
            ints(parent, x, y, size, size, 20, 20)
            b.putFloat(1f)
        }
        b.putLong(revision).putLong(epoch).putInt(80).putInt(40).putFloat(1.5f)
        if (empty) ints(0, 0) else {
            ints(80)
            ints(9, 10, -4, 0, 40, 40, 2, 0, 28, 40)
            ints(4, 20, 20, 0, 20, 20, 20, 0, 20, 20)
            ints(176)
            node(10, 0)
            node(11, 10, 4, 2, 8)
            node(12, 11, -1, 0, 4)
            node(20, 0)
        }
        b.edit()
        return b.array()
    }

    @Test fun preservesPaintOrderClipsAndSharedRoots() {
        val decoded = DesktopScene(scene(), null)
        assertEquals(listOf(9, 4), decoded.placements.map { it.id })
        assertEquals(-4, decoded.placements.first().content.x)
        assertEquals(2, decoded.placements.first().visible.x)
        assertEquals(listOf(10, 11, 12, 20), decoded.nodes.keys.toList())
        assertEquals(10, decoded.nodes.getValue(12).tree)
        assertEquals(20, decoded.nodes.getValue(20).tree)
        val shared = DesktopScene(scene { putInt(76, 10) }, decoded.stamp)
        assertEquals(listOf(10, 10), shared.placements.map { it.root })
    }

    @Test fun rejectsMalformedSnapshotsBeforeChangingStreams() {
        val current = Scene()
        current.applyDesktop(scene())
        fun reject(payload: ByteArray) {
            assertThrows(IllegalArgumentException::class.java) { current.applyDesktop(payload) }
        }
        val first = 36 + 2 * 40
        reject(scene(8) { putInt(first + 12, 11) }) // parent appears later
        reject(scene { putInt(first + 44, 10) }) // duplicate stream
        reject(scene { putLong(first + 4, 0) })
        reject(scene { putInt(first + 16, 1) }) // displaced root
        reject(scene { putInt(first + 44 + 32, 0) })
        reject(scene { putFloat(first + 40, Float.NaN) })
        reject(scene { putInt(72, 9) }) // duplicate placement
        reject(scene { putInt(76, 11) }) // child as root
        reject(scene { putInt(56, Int.MAX_VALUE) }) // overflowing clip
        reject(scene { putInt(64, 35) }) // clip exceeds content
        reject(scene { putInt(16, 16384).putInt(20, 16384) })
        reject(scene { putInt(28, 79) })
        reject(scene { putInt(first - 4, 0) })
        val valid = scene()
        for (size in valid.indices) reject(valid.copyOf(size))
        reject(valid + 0)
        assertEquals(DesktopStamp(7, 3), current.desktopStamp)
        assertTrue(current.desktopHasLayers)
        assertTrue(current.hasDesktopStream(12))
    }

    @Test fun stampsAreNonzeroAndIndependentlyMonotonicEvenWhenEmpty() {
        val current = Scene()
        for (invalid in listOf(scene(0, 1), scene(1, 0)))
            assertThrows(IllegalArgumentException::class.java) { current.applyDesktop(invalid) }
        current.applyDesktop(scene())
        current.applyDesktop(scene(7, 4, empty = true))
        assertFalse(current.desktopHasLayers)
        assertFalse(current.hasDesktopStream(10))
        for (stale in listOf(scene(8, 3), scene(6, 5)))
            assertThrows(IllegalArgumentException::class.java) { current.applyDesktop(stale) }
        assertEquals(DesktopStamp(7, 4), current.desktopStamp)
        current.applyDesktop(scene(8, 4))
        current.clear()
        assertNull(current.desktopStamp)
    }

    @Test fun compatibleStreamsKeepStagedDataUntilGenerationOrSizeChanges() {
        val current = Scene()
        current.applyDesktop(scene())
        val emptyList = ByteArray(4)
        repeat(1024) { current.stage(10, emptyList) }
        current.applyDesktop(scene(8) { putInt(40, -2) })
        assertThrows(IllegalArgumentException::class.java) { current.stage(10, emptyList) }
        val first = 36 + 2 * 40
        current.applyDesktop(scene(9) { putLong(first + 4, 6) })
        repeat(1024) { current.stage(10, emptyList) }
        current.applyDesktop(scene(10) { putLong(first + 4, 6).putInt(first + 24, 21).putInt(first + 32, 21) })
        current.stage(10, emptyList)
    }
}
