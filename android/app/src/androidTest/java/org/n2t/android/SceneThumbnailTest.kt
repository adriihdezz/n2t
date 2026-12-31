package org.n2t.android

import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class SceneThumbnailTest {
    @Test fun previewShowsCommittedPixelsWithoutPresentingOrConsumingDamage() {
        val scene = Scene()
        val packet = ByteArray(36 + 40 + 44).wire()
        fun ints(vararg values: Int) = values.forEach { packet.putInt(it) }
        packet.putLong(1).putLong(2).putInt(160).putInt(90).putFloat(1f)
        ints(40, 1, 7, 0, 0, 40, 40, 0, 0, 40, 40)
        packet.putInt(44).putInt(7).putLong(1)
        ints(0, 0, 0, 40, 40, 40, 40)
        packet.putFloat(1f)
        scene.applyDesktop(packet.array())
        scene.tile(7, 0, 0, 40, 40, IntArray(1600) { Color.MAGENTA })
        scene.commit(7)
        // Zoom the presented frame away from the only layer.
        val screen = Bitmap.createBitmap(160, 90, Bitmap.Config.ARGB_8888)
        scene.render(Canvas(screen), ViewerSurface.Viewport(Output(160, 90, 1f), zoom = Zoom(4f)))
        assertFalse(scene.dirty)
        assertFalse(scene.wasRendered(7))
        scene.tile(7, 0, 0, 40, 40, IntArray(1600) { Color.GREEN })
        val preview = checkNotNull(scene.thumbnail(Color.BLACK))
        assertEquals(160, preview.width)
        assertEquals(90, preview.height)
        assertEquals(Bitmap.Config.ARGB_8888, preview.config)
        assertEquals(Color.MAGENTA, preview.getPixel(20, 20))
        assertEquals(Color.BLACK, preview.getPixel(80, 45))
        assertFalse(scene.dirty)
        scene.commit(7)
        assertEquals(Color.GREEN, checkNotNull(scene.thumbnail(Color.BLACK)).getPixel(20, 20))
        assertTrue(scene.dirty)
        assertFalse(scene.wasRendered(7))
        assertEquals(DesktopStamp(1, 2), scene.desktopStamp)
    }
}
