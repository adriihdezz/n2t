package org.n2t.android

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Test

class OverviewThumbnailsTest {
    private val cache = OverviewThumbnails<Int>()
    private val stamp = DesktopStamp(5, 3)
    private fun key(id: Int) = MobileKey(id.toLong(), "a".repeat(32))
    private fun state(key: MobileKey) = MobileState(1, key, stamp.epoch, emptyList(), emptyList())

    private fun capture(id: Int) {
        val state = state(key(id))
        cache.request(state, stamp)
        cache.capture(state, stamp, { stamp }) { id }
    }

    @Test fun onlyEightMostRecentlyUsedLaunchesSurvive() {
        for (i in 1..8) capture(i)
        assertEquals(1, cache[key(1).rowKey])
        capture(9)
        assertNull(cache[key(2).rowKey])
        for (i in 1..9) if (i != 2) assertEquals(i, cache[key(i).rowKey])
        assertNull(cache[MobileKey(1, "b".repeat(32)).rowKey])
        assertNull(OverviewThumbnails<Int>()[key(1).rowKey])
    }

    @Test fun captureRequiresTheSameLaunchEpochAndPresentedRevision() {
        val current = state(key(1))
        val newer = stamp.copy(revision = 6)
        cache.request(current, null)
        cache.request(current, stamp.copy(epoch = 4))
        assertFalse(cache.requested)
        fun reject(state: MobileState, scene: DesktopStamp?, presented: DesktopStamp?) {
            cache.request(current, stamp)
            cache.capture(state, scene, { presented }) { error("stale capture") }
            assertFalse(cache.requested)
        }
        reject(state(MobileKey(1, "b".repeat(32))), stamp, stamp)
        reject(current.copy(inputEpoch = 4), stamp, stamp)
        reject(current, newer, stamp)
        reject(current, stamp, newer)
        reject(current, stamp, null)
        var painted: DesktopStamp? = stamp
        cache.request(current, stamp)
        cache.capture(current, stamp, { painted }) {
            painted = null
            1
        }
        assertNull(cache[key(1).rowKey])
    }

    @Test fun clearRevokesQueuedAndInFlightCapturesEvenAfterResumingTheSameTab() {
        capture(1)
        val current = state(key(2))
        cache.request(current, stamp)
        cache.clear()
        cache.capture(current, stamp, { stamp }) { error("cancelled capture") }
        assertNull(cache[key(1).rowKey])
        cache.request(current, stamp)
        cache.capture(current, stamp, { stamp }) {
            cache.clear()
            cache.request(current, stamp)
            2
        }
        assertNull(cache[key(2).rowKey])
        cache.capture(current, stamp, { stamp }) {
            cache.request(current, stamp)
            3
        }
        assertEquals(3, cache[key(2).rowKey])
        cache.capture(current, stamp, { stamp }) { error("duplicate capture") }
    }
}
