package org.n2t.android

import org.junit.Assert.assertEquals
import org.junit.Test

class ViewerQuickKeysTest {
    @Test fun bothPagesWrapUntilAllFourArrowsFitBesideTheControls() {
        for (screen in listOf(320, 360, 412)) {
            val width = screen - 16 // Viewer padding on both edges.
            assertEquals(QuickKeyLayout(screen == 412, 2, false),
                quickKeyLayout(width, false, 48, 48, 48, 8))
            assertEquals(QuickKeyLayout(screen == 412, 4, false),
                quickKeyLayout(width, true, 48, 48, 48, 8))
        }
    }

    @Test fun largeLabelsReserveTheirMeasuredWidthsOnBothPages() {
        for (screen in listOf(320, 360, 412)) {
            val width = screen - 16
            assertEquals(QuickKeyLayout(false, 2, false),
                quickKeyLayout(width, false, 64, 80, 48, 8))
            assertEquals(QuickKeyLayout(false, 4, false),
                quickKeyLayout(width, true, 64, 80, 48, 8))
        }
    }

    @Test fun switchingPagesKeepsControlsInPlaceEvenWhenLabelsAreWiderThanTheArrows() {
        for (width in 48..900) {
            for (label in listOf(48, 64, 120)) {
                val first = quickKeyLayout(width, false, label, 80, 48, 8)
                val arrows = quickKeyLayout(width, true, label, 80, 48, 8)
                val inline = width >= 192 + 8 + maxOf(2 * label + 8, 216)
                assertEquals(QuickKeyLayout(inline, if (width >= 2 * label + 8) 2 else 1, width < 192), first)
                assertEquals(first.inline, arrows.inline)
                assertEquals(first.stackControls, arrows.stackControls)
            }
        }
    }

    @Test fun onlyWholeTargetsFitAtEachBoundary() {
        fun arrows(width: Int) = quickKeyLayout(width, true, 0, 48, 48, 8)
        assertEquals(QuickKeyLayout(true, 4, false), arrows(384))
        assertEquals(QuickKeyLayout(false, 4, false), arrows(383))
        assertEquals(QuickKeyLayout(false, 4, false), arrows(216))
        assertEquals(QuickKeyLayout(false, 2, false), arrows(215))
        assertEquals(QuickKeyLayout(false, 2, false), arrows(160))
        assertEquals(QuickKeyLayout(false, 2, true), arrows(159))
        assertEquals(QuickKeyLayout(false, 2, true), arrows(104))
        assertEquals(QuickKeyLayout(false, 1, true), arrows(103))
        assertEquals(QuickKeyLayout(false, 1, false), quickKeyLayout(200, false, 100, 80, 48, 8))
    }
}
