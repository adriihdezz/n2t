package org.n2t.android

import android.view.KeyEvent
import android.view.inputmethod.BaseInputConnection

internal class ViewerInputConnection(private val viewer: ViewerSurface) :
    BaseInputConnection(viewer, true) {

    // BaseInputConnection keeps setComposingText in the local editable until finalized.
    override fun commitText(text: CharSequence, newCursorPosition: Int): Boolean {
        val value = text.toString()
        editable?.clear()
        super.finishComposingText()
        viewer.commit(value)
        return true
    }

    override fun finishComposingText(): Boolean {
        val value = editable?.toString().orEmpty()
        editable?.clear()
        viewer.commit(value)
        return super.finishComposingText()
    }

    override fun deleteSurroundingText(beforeLength: Int, afterLength: Int): Boolean =
        delete(beforeLength, afterLength, false)

    override fun deleteSurroundingTextInCodePoints(beforeLength: Int, afterLength: Int): Boolean =
        delete(beforeLength, afterLength, true)

    private fun delete(before: Int, after: Int, codePoints: Boolean): Boolean {
        if (before < 0 || after < 0) return false
        val local = editable
        if (!local.isNullOrEmpty()) {
            val count = if (codePoints) Character.codePointCount(local, 0, local.length) else local.length
            val start = if (codePoints) Character.offsetByCodePoints(local, local.length, -minOf(count, before))
                else (count - before).coerceAtLeast(0)
            local.delete(start, local.length)
            return true
        }
        if (before > 64 || after > 64) return false
        repeat(before) { viewer.key(42) }
        repeat(after) { viewer.key(76) }
        return true
    }

    override fun performEditorAction(actionCode: Int): Boolean {
        finishComposingText()
        viewer.key(40)
        return true
    }

    override fun sendKeyEvent(event: KeyEvent): Boolean {
        if (event.action == KeyEvent.ACTION_UP) return true
        if (event.action != KeyEvent.ACTION_DOWN) return false
        return when (event.keyCode) {
            KeyEvent.KEYCODE_DEL -> deleteSurroundingTextInCodePoints(1, 0)
            KeyEvent.KEYCODE_ENTER, KeyEvent.KEYCODE_NUMPAD_ENTER -> performEditorAction(0)
            else -> viewer.onKeyDown(event.keyCode, event)
        }
    }
}
