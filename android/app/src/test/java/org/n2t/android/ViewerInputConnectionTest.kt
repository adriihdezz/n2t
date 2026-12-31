package org.n2t.android

import android.view.KeyCharacterMap
import android.view.KeyEvent
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class ViewerInputConnectionTest {
    private data class Edit(val before: Int, val text: String)

    private var target = Any()
    private val edits = mutableListOf<Edit>()
    private var writable = true
    private val tail = ImeTail { current, before, after, text ->
        assertEquals(target, current)
        assertEquals(0, after)
        edits.add(Edit(before, text))
        writable
    }.apply { reset(target) }

    private fun replace(value: String, start: Int = tail.text.length, composing: Boolean = false) =
        tail.replace(start, tail.text.length, value, 1, composing)

    @Test fun onlyPointerReleaseCanKeepThePressStampAcrossAPaint() {
        val viewport = ViewerSurface.Viewport(Output(800, 600, 1f), Any())
        val down = DesktopStamp(1, 7)
        val repaint = DesktopStamp(3, 7)
        assertTrue(viewport.acceptsInput(true, down, down))
        assertFalse(viewport.acceptsInput(true, down, repaint))
        assertTrue(viewport.acceptsInput(true, down, repaint, pointerRelease = true))
        assertFalse(viewport.acceptsInput(true, down, repaint.copy(epoch = 8), pointerRelease = true))
        assertFalse(viewport.acceptsInput(true, down, null, pointerRelease = true))
        assertFalse(viewport.acceptsInput(true, repaint, down, pointerRelease = true))
        assertFalse(viewport.withFocus(false, true).acceptsInput(true, down, repaint, pointerRelease = true))
    }

    @Test fun releaseNeedsTheOriginalButtonAndStampAndCannotOutliveTheWriter() {
        val capture = NativeClient.PointerCapture()
        val press = DesktopStamp(1, 7)
        assertFalse(capture.accept(2, 1, press))
        assertTrue(capture.accept(1, 1, press))
        assertFalse(capture.accept(2, 3, press))
        assertFalse(capture.accept(2, 1, press.copy(revision = 2)))
        assertFalse(capture.accept(2, 1, press.copy(epoch = 8)))
        assertTrue(capture.accept(2, 1, press))
        assertFalse(capture.accept(2, 1, press))

        assertTrue(capture.accept(1, 1, press))
        capture.reset()
        assertFalse(capture.accept(2, 1, press))
    }

    @Test fun standalonePauseRejectsInputEvenWhileAndroidStillReportsWindowFocus() {
        val active = ViewerSurface.Viewport(Output(800, 600, 1f), Any())
        val capture = NativeClient.PointerCapture()
        assertTrue(capture.accept(1, 1, null))
        assertTrue(active.acceptsInput(false, null, null, pointerRelease = true))
        val paused = active.withFocus(resumed = false, gained = true)
        assertTrue(capture.accept(2, 1, null))
        assertFalse(paused.acceptsInput(false, null, null))
        assertFalse(active.copy(output = null).acceptsInput(false, null, null))
        assertTrue(paused.withFocus(true, true).acceptsInput(false, null, null))
    }

    @Test fun onlyVirtualHardwareTextPairsBypassTheIme() {
        val virtual = KeyCharacterMap.VIRTUAL_KEYBOARD
        val sent = mutableListOf<Int>()
        fun route(action: Int, code: Int, printing: Boolean = false, device: Int = virtual, flags: Int = 0) =
            handleBeforeIme(device, flags, action, code, printing) { sent.add(code) }

        for (action in listOf(KeyEvent.ACTION_DOWN, KeyEvent.ACTION_UP)) {
            assertTrue(route(action, KeyEvent.KEYCODE_A, printing = true))
            assertTrue(route(action, KeyEvent.KEYCODE_SPACE))
            assertTrue(route(action, KeyEvent.KEYCODE_ENTER))
            assertTrue(route(action, KeyEvent.KEYCODE_NUMPAD_ENTER))
            assertFalse(route(action, KeyEvent.KEYCODE_DEL))
            assertFalse(route(action, KeyEvent.KEYCODE_A, printing = true, device = 1))
            assertFalse(route(action, KeyEvent.KEYCODE_A, printing = true, flags = KeyEvent.FLAG_SOFT_KEYBOARD))
            assertFalse(route(action, KeyEvent.KEYCODE_ENTER, flags = KeyEvent.FLAG_SOFT_KEYBOARD or KeyEvent.FLAG_EDITOR_ACTION))
            assertEquals(listOf(KeyEvent.KEYCODE_A, KeyEvent.KEYCODE_SPACE, KeyEvent.KEYCODE_ENTER,
                KeyEvent.KEYCODE_NUMPAD_ENTER), sent)
        }
        assertFalse(route(KeyEvent.ACTION_MULTIPLE, KeyEvent.KEYCODE_A, printing = true))
        assertEquals(4, sent.size)
    }

    @Test fun composingUpdatesStayLocalAndFinishOnce() {
        assertTrue(replace("one "))
        assertTrue(replace("t", composing = true))
        assertTrue(replace("two", 4, composing = true))
        assertTrue(tail.delete(1, 0, false, 4))
        assertEquals("one tw", tail.text)
        assertEquals(listOf(Edit(0, "one ")), edits)
        assertTrue(tail.finish())
        assertTrue(tail.finish())
        assertEquals(listOf(Edit(0, "one "), Edit(0, "tw")), edits)
        assertEquals("one tw", tail.text)
    }

    @Test fun recommittingARegionChangesOnlyTheVerifiedSuffix() {
        assertTrue(replace("a cat"))
        assertTrue(tail.suffix(2, 5))
        assertTrue(tail.finish())
        assertTrue(replace("dog", 2, composing = true))
        assertTrue(replace("cats", 2))
        assertTrue(tail.finish())
        assertTrue(replace("fox", 2))
        assertEquals(listOf(Edit(0, "a cat"), Edit(0, "s"), Edit(4, "fox")), edits)
        assertEquals("a fox", tail.text)
    }

    @Test fun nestedDeleteAndCommitAreOneAcceptedReplacement() {
        assertTrue(replace("teh"))
        tail.begin()
        tail.begin()
        assertTrue(tail.delete(3, 0, false, -1))
        assertTrue(tail.end(false))
        assertTrue(replace("the"))
        assertEquals(1, edits.size)
        assertFalse(tail.end(false))
        assertEquals(listOf(Edit(0, "teh"), Edit(2, "he")), edits)
    }

    @Test fun startingTheNextWordInTheSameBatchCannotLoseTheCommitOnFocusChange() {
        tail.begin()
        assertTrue(replace("one "))
        assertTrue(replace("t", composing = true))
        assertTrue(edits.isEmpty())
        assertFalse(tail.end(true))
        assertTrue(tail.verify(target, "one t", true))
        assertFalse(tail.verify(null, tail.text, true))
        assertTrue(tail.needsRestart)
        assertEquals(listOf(Edit(0, "one ")), edits)
    }

    @Test fun deletedUnicodeCommitNeverReachesTheRemoteCursor() {
        tail.begin()
        assertTrue(replace("猫"))
        assertTrue(tail.delete(1, 0, true, -1))
        assertTrue(replace("dog", composing = true))
        assertFalse(tail.end(true))
        assertTrue(edits.isEmpty())
        assertEquals("dog", tail.text)
        assertTrue(tail.finish())
        assertEquals(listOf(Edit(0, "dog")), edits)
    }

    @Test fun nestedRecompositionKeepsOnlyTheUndeletedCommit() {
        tail.begin()
        assertTrue(replace("one cat"))
        tail.begin()
        assertTrue(tail.delete(3, 0, false, -1))
        assertTrue(replace("cats", composing = true))
        assertTrue(tail.end(true))
        assertTrue(edits.isEmpty())
        assertFalse(tail.end(true))
        assertEquals(listOf(Edit(0, "one ")), edits)
        assertEquals("one cats", tail.text)
        assertTrue(replace("dog", 4, composing = true))
        assertTrue(tail.finish())
        assertEquals(listOf(Edit(0, "one "), Edit(0, "dog")), edits)
    }

    @Test fun deletingPastAStagedSpaceWaitsForAutocorrect() {
        assertTrue(replace("teh"))
        tail.begin()
        assertTrue(replace(" "))
        assertTrue(tail.delete(4, 0, false, -1))
        assertTrue(replace("the", composing = true))
        assertFalse(tail.end(true))
        assertEquals(listOf(Edit(0, "teh")), edits)
        assertTrue(tail.finish())
        assertEquals(listOf(Edit(0, "teh"), Edit(2, "he")), edits)
    }

    @Test fun nestedMixedBatchSendsTheCommitThenTheRevisedDraftAndEnterOnce() {
        val prefix = "😀" + "a".repeat(64)
        tail.begin()
        tail.begin()
        assertTrue(replace(prefix))
        assertTrue(replace("t", composing = true))
        assertTrue(tail.end(true))
        assertTrue(edits.isEmpty())
        assertFalse(tail.end(true))
        assertEquals(listOf(Edit(0, prefix)), edits)
        assertEquals(2, tail.trimmed)
        assertEquals("a".repeat(64) + "t", tail.text)
        assertTrue(replace("two", prefix.length - tail.trimmed, composing = true))
        assertTrue(tail.action())
        assertTrue(tail.finish())
        assertEquals(listOf(Edit(0, prefix), Edit(0, "two"), Edit(0, "\n")), edits)
    }

    @Test fun targetChangeBeforeBatchEndDiscardsBothCommitAndDraft() {
        tail.begin()
        assertTrue(replace("one "))
        assertTrue(replace("t", composing = true))
        assertFalse(tail.verify(Any(), tail.text, true))
        assertFalse(tail.end(true))
        assertTrue(tail.needsRestart)
        assertTrue(edits.isEmpty())
    }

    @Test fun deleteWaitsForItsComposingReplacement() {
        assertTrue(replace("teh"))
        tail.begin()
        assertTrue(tail.delete(3, 0, true, -1))
        assertTrue(replace("the", composing = true))
        assertFalse(tail.end(true))
        assertEquals(listOf(Edit(0, "teh")), edits)
        assertTrue(tail.finish())
        assertEquals(listOf(Edit(0, "teh"), Edit(2, "he")), edits)
    }

    @Test fun failedPreflightNeverSendsTheDeleteOrEnter() {
        assertTrue(replace("safe"))
        for (invalid in listOf("x\u0000", "\ud800", "\udc00", "\ud800a")) {
            tail.begin()
            assertTrue(tail.delete(4, 0, false, -1))
            assertFalse(replace(invalid))
            assertFalse(tail.end(false))
            assertEquals("safe", tail.text)
        }
        assertEquals(listOf(Edit(0, "safe")), edits)
        writable = false
        assertTrue(replace("lost", 0, composing = true))
        assertFalse(tail.action())
        writable = true
        assertTrue(tail.finish())
        assertEquals("safe", tail.text)
        assertEquals(listOf(Edit(0, "safe"), Edit(4, "lost")), edits)
    }

    @Test fun utf16OffsetsNeverSplitPairsDuringLocalComposition() {
        assertTrue(replace("A😀", composing = true))
        assertFalse(tail.delete(1, 0, false, -1))
        assertFalse(replace("x", 2))
        assertTrue(replace("😁", 1, composing = true))
        assertTrue(tail.delete(2, 0, false, 0))
        assertTrue(replace("😀z", composing = true))
        assertTrue(tail.delete(2, 0, true, 0))
        assertEquals("A", tail.text)
        assertTrue(tail.finish())
        assertEquals(listOf(Edit(0, "A")), edits)
    }

    @Test fun ordinaryBackspaceAfterAnExplicitArrowResetUsesTheNewGeneration() {
        assertTrue(replace("word"))
        target = Any()
        tail.reset(target)
        assertTrue(tail.verify(target, "", false))
        assertFalse(tail.deleteSurroundingText(2, 0, -1))
        assertFalse(tail.deleteSurroundingText(1, 1, -1))
        tail.begin()
        assertFalse(tail.deleteSurroundingText(1, 0, -1))
        assertFalse(tail.end(false))
        assertTrue(tail.deleteSurroundingText(1, 0, -1))
        assertEquals(listOf(Edit(0, "word"), Edit(1, "")), edits)
    }

    @Test fun ordinaryBackspaceAfterUnicodeSendsOneKeyAndForgetsTheSuffix() {
        for (value in listOf("café", "a😀", "e\u0301", "👩‍💻", "猫x")) {
            edits.clear()
            assertTrue(replace(value))
            assertFalse(tail.deleteSurroundingText(2, 0, -1))
            assertTrue(tail.deleteSurroundingText(1, 0, -1))
            assertEquals("", tail.text)
            assertTrue(tail.finish())
            assertEquals(listOf(Edit(0, value), Edit(1, "")), edits)
        }
    }

    @Test fun ordinaryBackspaceCannotFollowAReboundTargetOrBypassARejectedEdit() {
        assertTrue(replace("猫"))
        writable = false
        assertFalse(tail.deleteSurroundingText(1, 0, -1))
        assertEquals("猫", tail.text)
        writable = true
        val next = Any()
        assertTrue(tail.verify(next, tail.text, false))
        assertTrue(tail.verify(next, "", false))
        assertFalse(tail.deleteSurroundingText(1, 0, -1))
        assertEquals(listOf(Edit(0, "猫"), Edit(1, "")), edits)
    }

    @Test fun delayedDeleteKeyCannotFollowAReadOntoAnotherTarget() {
        assertTrue(replace("old"))
        target = Any()
        assertTrue(tail.verify(target, "old", false))
        assertTrue(tail.verify(target, "", false))
        assertFalse(tail.deleteKey(-1))
        assertFalse(tail.deleteSurroundingText(1, 0, -1))
        assertEquals(listOf(Edit(0, "old")), edits)

        tail.reset(target)
        tail.begin()
        assertFalse(tail.deleteKey(-1))
        assertFalse(tail.end(false))
        assertTrue(tail.deleteKey(-1))
        assertTrue(tail.deleteKey(-1))
        assertTrue(replace("😀", composing = true))
        assertTrue(tail.deleteKey(0))
        assertEquals("", tail.text)
        assertEquals(listOf(Edit(0, "old"), Edit(0, "\b"), Edit(0, "\b")), edits)
    }

    @Test fun ordinaryBackspaceKeepsVerifiedAsciiAndNeverGuessesDuringAutocorrect() {
        assertTrue(replace("cat"))
        assertTrue(tail.deleteSurroundingText(1, 0, -1))
        assertEquals("ca", tail.text)
        assertTrue(replace("猫"))
        assertFalse(tail.deleteSurroundingText(1, 0, 2))
        tail.begin()
        assertTrue(tail.deleteSurroundingText(1, 0, -1))
        assertTrue(replace("dog"))
        assertFalse(tail.end(false))
        assertEquals("ca猫", tail.text)
        assertEquals(listOf(Edit(0, "cat"), Edit(1, ""), Edit(0, "猫")), edits)
    }

    @Test fun unicodeCommitsNeverBecomeAmbiguousRemoteBackspaces() {
        for (cluster in listOf("e\u0301", "👩‍💻", "🇪🇸", "👍🏽", "\u0301")) {
            tail.reset(target)
            edits.clear()
            assertTrue(replace(cluster, composing = true))
            assertTrue(tail.finish())
            assertFalse(tail.delete(1, 0, true, -1))
            assertFalse(tail.delete(cluster.length, 0, false, -1))
            assertFalse(replace("x", 0))
            tail.begin()
            assertTrue(replace("x", 0))
            assertFalse(tail.end(false))
            assertEquals(cluster, tail.text)
            assertTrue(replace("中"))
            assertEquals(listOf(Edit(0, cluster), Edit(0, "中")), edits)
            assertTrue(replace(" cat"))
            assertTrue(replace("dog", tail.text.length - 3))
            assertEquals(Edit(3, "dog"), edits.last())
        }
    }

    @Test fun boundingTheTailKeepsWholeCharactersAndRejectsUnknownRanges() {
        val known = "😀".repeat(64)
        assertTrue(replace("older$known"))
        assertEquals(known, tail.text)
        assertFalse(tail.delete(65, 0, true, -1))
        assertFalse(tail.delete(Int.MAX_VALUE, 0, false, -1))
        assertFalse(tail.delete(-1, 0, false, -1))
        assertFalse(tail.delete(1, 1, true, -1))
        assertFalse(tail.replace(0, 2, "x", 1, false))
        assertFalse(tail.replace(0, known.length, "x", 0, false))
        assertFalse(tail.suffix(-1, known.length))
        assertFalse(tail.suffix(0, known.length + 1))
        assertFalse(tail.delete(128, 0, false, -1))
        val ascii = "a".repeat(64)
        assertTrue(replace(ascii))
        assertTrue(tail.delete(64, 0, false, -1))
        assertFalse(tail.delete(1, 0, true, -1))
        assertEquals(listOf(Edit(0, "older$known"), Edit(0, ascii), Edit(64, "")), edits)
    }

    @Test fun unexpectedEditableDiscardsTheUnverifiedTail() {
        assertTrue(replace("first"))
        assertTrue(replace("draft", 0, composing = true))
        assertFalse(tail.verify(target, "other", true))
        assertFalse(tail.delete(1, 0, true, -1))
        assertTrue(tail.finish())
        assertEquals(listOf(Edit(0, "first")), edits)
    }

    @Test fun targetChangeDiscardsStagedEdits() {
        assertTrue(replace("first"))
        tail.begin()
        assertTrue(tail.delete(2, 0, true, -1))
        assertFalse(tail.verify(null, tail.text, false))
        assertFalse(tail.end(false))
        assertEquals("", tail.text)
        assertTrue(tail.needsRestart)
    }

    @Test fun readingTheEditableCannotRearmAStaleComposition() {
        assertTrue(replace("draft", composing = true))
        val next = Any()
        assertFalse(tail.verify(next, "draft", true))
        assertTrue(tail.needsRestart)
        assertFalse(tail.verify(next, "", false))
        assertFalse(replace("stale"))
        assertFalse(tail.verify(target, "", false))
        assertTrue(tail.finish())
        assertTrue(edits.isEmpty())
    }

    @Test fun editorActionFollowsAcceptedCompositionAndResetsHistory() {
        assertTrue(replace("abc"))
        tail.begin()
        assertTrue(replace("xyz", 0, composing = true))
        assertTrue(tail.action())
        assertEquals(1, edits.size)
        assertFalse(tail.end(false))
        assertTrue(tail.finish())
        assertEquals(listOf(Edit(0, "abc"), Edit(3, "xyz"), Edit(0, "\n")), edits)
        assertEquals("", tail.text)
    }
}
