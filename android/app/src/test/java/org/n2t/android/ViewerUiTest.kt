package org.n2t.android

import java.io.File
import java.util.zip.ZipEntry
import java.util.zip.ZipOutputStream
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotSame
import org.junit.Assert.assertNull
import org.junit.Assert.assertSame
import org.junit.Assert.assertThrows
import org.junit.Assert.assertTrue
import org.junit.Test

class ViewerUiTest {
    private val output = Output(1000, 800, 2f)
    private val writer = Any()
    private val focus = Any()

    @Test fun onlyDuplicateHostNamesExposeTheEndpointOnCards() {
        val ssh = HostProfile("Work", "::1", 22, "", "", "alice", "SHA256:" + "A".repeat(43))
        val tcp = HostProfile("Lab", "lab.example", 7420, "0".repeat(64), "1".repeat(64))
        assertNull(ssh.cardEndpoint(listOf(ssh, tcp)))
        val other = ssh.copy(sshUser = "bob")
        val duplicate = tcp.copy(name = ssh.name)
        val profiles = listOf(ssh, other, duplicate)
        assertEquals("alice@[::1]:22", ssh.cardEndpoint(profiles))
        assertEquals("bob@[::1]:22", other.cardEndpoint(profiles))
        assertEquals("lab.example:7420", duplicate.cardEndpoint(profiles))
    }

    @Test fun retryCannotBeClaimedAfterCancellationOrAFirstClaim() {
        val retry = ViewerRetry()
        assertFalse(retry.take())
        retry.schedule(1000L)
        retry.cancel()
        assertNull(retry.deadline)
        assertFalse(retry.take())

        retry.schedule(2000L)
        assertEquals(2000L, retry.deadline)
        assertTrue(retry.take())
        assertNull(retry.deadline)
        assertFalse(retry.take())
    }

    @Test fun inputFollowsTheWriterAcrossRepaintsButNeverAcrossMovesOrFocusChanges() {
        val target = ImeTarget()
        fun desktop(revision: Long, epoch: Long) =
            Fit(output, 500, 400, stamp = DesktopStamp(revision, epoch))
        val first = requireNotNull(target.current(desktop(1, 5), writer))
        assertSame(first, target.current(desktop(2, 5).withZoom(Zoom(2f)), writer))
        val moved = requireNotNull(target.current(desktop(2, 6), writer))
        assertNotSame(first, moved)
        target.reset()
        val focused = requireNotNull(target.current(desktop(2, 6), writer))
        assertNotSame(moved, focused)
        assertNull(target.current(desktop(2, 6), null))
        assertNotSame(focused, target.current(desktop(2, 6), writer))
        assertNull(target.current(null, writer))
        assertNull(target.current(Fit(output, 500, 400, stamp = DesktopStamp(3, 7), inputEpoch = 0), writer))
    }

    @Test fun standaloneRootReuseCannotInheritAnEdit() {
        val target = ImeTarget()
        fun root(epoch: Long) = Fit(output, 500, 400, root = 3, inputEpoch = epoch)
        val first = requireNotNull(target.current(root(1), writer))
        assertSame(first, target.current(root(1), writer))
        assertNotSame(first, target.current(root(2), writer))
    }

    @Test fun standbyBetweenImeCallbacksRevokesTheCompositionOnTheSamePaintedRoot() {
        val target = ImeTarget()
        val fit = Fit(output, 500, 400, root = 3)
        val tail = ImeTail { _, _, _, _ -> error("stale edit") }
        tail.reset(target.current(fit, writer))
        assertTrue(tail.replace(0, 0, "word", 1, true))
        // The worker has lost and regained write access since the last IME callback.
        assertFalse(tail.verify(target.current(fit, Any()), "word", true))
        assertTrue(tail.needsRestart)
        assertEquals("", tail.text)
    }

    @Test fun sheetPasteChecksTheTapBeforeReadingAndAgainBeforeSending() {
        val sheet = ViewerSurface.Viewport(output, focus).withFocus(true, false, openingSheet = true)
        val frame = Fit(output, 500, 400, stamp = DesktopStamp(1, 5))
        val tap = ControlTarget(frame, writer, requireNotNull(sheet.focus))
        val returned = sheet.withFocus(true, true).focus
        val refocused = sheet.withFocus(true, false).withFocus(true, true).focus
        val moved = Fit(output, 500, 400, stamp = DesktopStamp(2, 6))
        assertTrue(tap.canReadClipboard(frame, writer, returned, true, false))
        assertFalse(tap.canReadClipboard(frame, writer, returned, false, false))
        assertFalse(tap.canReadClipboard(frame, writer, returned, true, true))
        assertFalse(tap.canReadClipboard(moved, writer, returned, true, false))
        assertFalse(tap.canReadClipboard(frame, null, returned, true, false))
        assertFalse(tap.canReadClipboard(frame, Any(), returned, true, false))
        assertFalse(tap.canReadClipboard(frame, writer, refocused, true, false))
        tap.send(frame, writer, refocused, { error("stale edit") }) { error("stale paste") }
        tap.send(moved, writer, returned, { error("wrong tab") }) { error("stale paste") }
    }

    @Test fun convertedPasteStillRequiresTheOriginalWriterAndPaintedRoot() {
        fun root(epoch: Long) = Fit(output, 500, 400, root = 3, inputEpoch = epoch)
        val target = ControlTarget(root(1), writer, focus)
        val bytes = normalizePaste("猫\r\n").toByteArray(Charsets.UTF_8)
        val sent = mutableListOf<String>()
        fun paste(frame: Fit?, generation: Any?) {
            target.send(frame, generation, focus, { true }) {
                assertNull(it)
                sent.add(bytes.decodeToString())
            }
        }
        paste(root(2), writer)
        paste(root(1), Any())
        paste(null, writer)
        assertTrue(sent.isEmpty())
        paste(root(1), writer)
        assertEquals(listOf("猫\n"), sent)
    }

    @Test fun toolbarCommitsTheDraftBeforeTheKeyAndStopsOnFailure() {
        val frame = Fit(output, 500, 400, stamp = DesktopStamp(1, 5))
        val target = ControlTarget(frame, writer, focus)
        val sent = mutableListOf<String>()
        val tail = ImeTail { _, _, _, text -> sent.add(text) }
        tail.reset(writer)
        assertTrue(tail.replace(0, 0, "word", 1, true))
        target.send(frame, writer, focus, tail::finish) {
            assertEquals(frame.stamp, it)
            sent.add("Tab")
        }
        target.send(frame, writer, focus, { false }) { error("key after rejected edit") }
        assertEquals(listOf("word", "Tab"), sent)
    }

    @Test fun viewerBarsReserveSurfaceSpaceWithOrWithoutABanner() {
        for (height in 1..400) for (banner in listOf(0, 80, 500)) for (bottom in listOf(48, 96, 216)) {
            val layout = ViewerBars(height, banner, 48, bottom)
            val used = layout.bannerHeight + (if (layout.showHeader) 48 else 0) +
                (if (layout.showBottom) bottom else 0)
            assertTrue(height - used >= minOf(48, (height + 1) / 2))
            if (layout.showBottom) assertTrue(layout.showHeader)
        }
        assertFalse(ViewerBars(80, 0, 48, 96).showHeader)
        assertTrue(ViewerBars(96, 0, 48, 96).showHeader)
        assertFalse(ViewerBars(200, 80, 48, 96).showBottom)
        assertTrue(ViewerBars(272, 80, 48, 96).showBottom)
    }

    @Test fun navigationKeepsTheCenterAndNeverShrinksTargetsToFit() {
        for (width in 48..900) {
            for (widest in listOf(48, 65, 110)) {
                val slots = navigationSlots(width, widest, 48, 8)
                assertTrue(slots in listOf(1, 3, 5))
                assertTrue(slots * 48 + (slots - 1) * 8 <= width)
                if (slots == 5) assertTrue(5 * widest + 32 <= width)
            }
        }
        assertEquals(1, navigationSlots(159, 48, 48, 8))
        assertEquals(3, navigationSlots(160, 48, 48, 8))
        assertEquals(5, navigationSlots(272, 48, 48, 8))
        assertEquals(3, navigationSlots(304, 90, 48, 8))
        assertEquals(5, navigationSlots(640, 90, 48, 8))
        assertFalse(fitsRow(343, 4, 80, 8))
        assertTrue(fitsRow(344, 4, 80, 8))
    }

    @Test fun workspaceSheetTransitionsKeepFocusButPauseAndExternalBlurRevokeTheTap() {
        val viewer = ViewerSurface.Viewport(output).withFocus(resumed = true, gained = true)
        val controls = viewer.withFocus(true, false, openingSheet = true)
        val commands = controls.withFocus(true, true).withFocus(true, false, openingSheet = true)
        assertTrue(commands.focused)
        assertSame(viewer.focus, commands.focus)
        val tap = requireNotNull(commands.focus)
        val stamp = DesktopStamp(7, 4) // Already repainted while the sheet was open.
        val returned = commands.withFocus(true, true)
        assertTrue(returned.acceptsAction(tap, stamp, stamp))
        assertFalse(returned.acceptsAction(tap, stamp, DesktopStamp(8, 4)))
        assertFalse(returned.acceptsAction(tap, stamp, DesktopStamp(7, 5)))
        assertFalse(returned.acceptsAction(tap, stamp, null))
        for (lost in listOf(commands.withFocus(false, true, openingSheet = true),
                            commands.withFocus(true, false))) {
            assertFalse(lost.focused)
            assertFalse(lost.withFocus(true, false, openingSheet = true).focused)
            assertFalse(lost.withFocus(true, true).acceptsAction(tap, stamp, stamp))
        }
    }

    @Test fun upwardBarSwipeInvokesItsActionOnceAndNeverChangesTab() {
        var opens = 0
        val swipe = TabSwipe(Cursor(100f, 20f), 2f) { opens++ }
        assertNull(swipe.update(Cursor(90f, -75f)))
        assertFalse(swipe.finished)
        assertNull(swipe.update(Cursor(90f, -76f)))
        assertTrue(swipe.finished)
        assertNull(swipe.update(Cursor(100f, -150f)))
        assertNull(swipe.update(Cursor(300f, 20f)))
        assertEquals(1, opens)
    }

    @Test fun reportUsesPackagedNativeMetadataAndOnlyIncludesRequestedTimings() {
        val apk = File.createTempFile("private-host", ".apk")
        val abis = arrayOf("arm64-v8a", "x86_64")
        try {
            ZipOutputStream(apk.outputStream()).use {
                it.putNextEntry(ZipEntry("lib/x86_64/libn2t_android.so"))
                it.write("other ABI".toByteArray())
                it.putNextEntry(ZipEntry("lib/arm64-v8a/libn2t_android.so"))
                it.write("123456789".repeat(4096).toByteArray())
            }
            val native = nativeIdentity(apk.path, abis)
            assertEquals("arm64-v8a · SHA-256 2424c8b24db2a110", native)
            assertEquals("unavailable", nativeIdentity(apk.path, arrayOf("x86")))
            fun report(timing: String? = null, kernel: String? = "6.6.1-android16+") =
                androidReport(native, "16", 36, kernel, 1080, 1920, 420, true, ScalePreset.NORMAL, timing)
            assertTrue(native in report())
            assertTrue("OS Android 16 (API 36)" in report())
            assertTrue("Kernel 6.6.1-android16+" in report())
            assertTrue("Kernel unavailable" in report(kernel = null))
            assertFalse("private-host" in report(kernel = "6.6\nprivate-host"))
            assertTrue("Display 1080×1920 px, 420 dpi" in report())
            assertTrue("Input Trackpad, scale normal" in report())
            assertFalse("private-host" in report())
            assertFalse("Timing" in report())
            assertTrue("p95 20 ms" in report("p95 20 ms"))
            assertFalse("p95" in report())
        } finally {
            apk.delete()
        }
        assertEquals("unavailable", nativeIdentity(apk.path, abis))
    }
}
