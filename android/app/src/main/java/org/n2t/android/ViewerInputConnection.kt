package org.n2t.android

import android.text.Editable
import android.text.Selection
import android.text.SpannableString
import android.text.SpannableStringBuilder
import android.view.KeyEvent
import android.view.inputmethod.BaseInputConnection
import android.view.inputmethod.InputMethodManager
import android.view.inputmethod.TextAttribute

internal class ViewerInputConnection(private val viewer: ViewerSurface) :
    BaseInputConnection(viewer, true) {

    private val local = SpannableStringBuilder().apply { Selection.setSelection(this, 0) }
    private val tail = ImeTail { target, before, after, text ->
        // Keep the painted root stable from target validation through enqueue.
        synchronized(viewer.client) { viewer.imeEdit(target, before, after, text) }
    }.apply { reset(viewer.imeTarget()) }
    private var closed = false
    private val composing get() = getComposingSpanStart(local)
    private val start get() = minOf(Selection.getSelectionStart(local), Selection.getSelectionEnd(local))
    private val end get() = maxOf(Selection.getSelectionStart(local), Selection.getSelectionEnd(local))

    override fun getEditable(): Editable {
        ready()
        return local
    }

    private fun ready(): Boolean {
        if (closed) return false
        val valid = tail.verify(viewer.imeTarget(), local, composing >= 0 || start != end)
        if (tail.needsRestart) {
            // Even a read can discover a lost composition. Retire this connection before restarting.
            closed = true
            show()
            viewer.context.getSystemService(InputMethodManager::class.java)?.restartInput(viewer)
            return false
        }
        if (!tail.text.contentEquals(local)) show()
        if (!tail.suffix(start, end) || composing >= 0 && !tail.suffix(composing, getComposingSpanEnd(local))) {
            tail.reset(null)
            show()
            return false
        }
        return valid
    }

    private fun show(span: Int = -1) {
        removeComposingSpans(local)
        local.clear()
        if (span in 0 until tail.text.length) {
            local.append(tail.text, 0, span)
            local.append(SpannableString(tail.text.substring(span)).also { setComposingSpans(it) })
        } else local.append(tail.text)
        Selection.setSelection(local, local.length)
        updateSelection()
    }

    private fun updateSelection() {
        if (!tail.inBatch && !closed) {
            viewer.context.getSystemService(InputMethodManager::class.java)?.updateSelection(
                viewer, Selection.getSelectionStart(local), Selection.getSelectionEnd(local),
                composing, getComposingSpanEnd(local))
        }
    }

    override fun beginBatchEdit(): Boolean {
        if (!ready() && !tail.inBatch) return false
        tail.begin()
        return true
    }

    override fun endBatchEdit(): Boolean {
        if (!tail.inBatch) return false
        val valid = ready()
        val more = tail.end(composing >= 0)
        if (!valid || !tail.text.contentEquals(local)) {
            show(if (valid && tail.trimmed > 0) composing - tail.trimmed else -1)
        } else updateSelection()
        return more
    }

    override fun setSelection(start: Int, end: Int): Boolean {
        if (!ready() || !tail.suffix(minOf(start, end), maxOf(start, end))) return tail.reject()
        Selection.setSelection(local, start, end)
        updateSelection()
        return true
    }

    override fun setComposingRegion(start: Int, end: Int): Boolean {
        if (!ready() || !tail.suffix(minOf(start, end), maxOf(start, end)) ||
            this.start != local.length) return tail.reject()
        if (start == end) return finishComposingText()
        show(minOf(start, end))
        return true
    }

    override fun setComposingText(text: CharSequence, newCursorPosition: Int) =
        replace(text, newCursorPosition, true)

    override fun commitText(text: CharSequence, newCursorPosition: Int) =
        replace(text, newCursorPosition, false)

    override fun replaceText(start: Int, end: Int, text: CharSequence, newCursorPosition: Int,
                             textAttribute: TextAttribute?) =
        replace(text, newCursorPosition, false, minOf(start, end), maxOf(start, end))

    private fun replace(text: CharSequence, cursor: Int, compose: Boolean,
                        from: Int? = null, to: Int? = null): Boolean {
        if (!ready()) return false
        val a = from ?: if (composing >= 0) composing else start
        val b = to ?: if (composing >= 0) getComposingSpanEnd(local) else end
        val accepted = tail.replace(a, b, text.toString(), cursor, compose)
        if (accepted || !tail.text.contentEquals(local)) show(if (accepted && compose) a else -1)
        return accepted
    }

    override fun finishComposingText(): Boolean {
        if (!ready()) return false
        if (composing < 0) return true
        val accepted = tail.finish()
        show()
        return accepted
    }

    // Toolbar taps and pre-IME keys keep focus. Never split a batch or finish a stale composition.
    fun finishForControl() = closed || !tail.inBatch && (composing < 0 || finishComposingText())

    // Called under the client lock immediately after an accepted toolbar arrow resets the target.
    fun resetAfterToolbarArrow() {
        if (closed || tail.inBatch || composing >= 0 || start != end) return
        tail.reset(viewer.imeTarget())
        show()
    }

    override fun deleteSurroundingText(beforeLength: Int, afterLength: Int) =
        delete { tail.deleteSurroundingText(beforeLength, afterLength, it) }

    override fun deleteSurroundingTextInCodePoints(beforeLength: Int, afterLength: Int) =
        delete { tail.delete(beforeLength, afterLength, true, it) }

    private inline fun delete(operation: (Int) -> Boolean): Boolean {
        if (!ready() || start != local.length) return tail.reject()
        val span = composing
        val accepted = operation(span)
        if (accepted || !tail.text.contentEquals(local)) show(if (accepted) span else -1)
        return accepted
    }

    override fun performEditorAction(actionCode: Int): Boolean {
        if (!ready() || start != local.length) return tail.reject()
        val accepted = tail.action()
        show()
        return accepted
    }

    override fun sendKeyEvent(event: KeyEvent): Boolean {
        if (event.action == KeyEvent.ACTION_UP) return true
        if (event.action != KeyEvent.ACTION_DOWN) return false
        return when (event.keyCode) {
            KeyEvent.KEYCODE_DEL -> delete(tail::deleteKey)
            KeyEvent.KEYCODE_ENTER, KeyEvent.KEYCODE_NUMPAD_ENTER -> performEditorAction(0)
            else -> {
                if (!ready() || tail.inBatch || !finishComposingText()) return tail.reject()
                viewer.onKeyDown(event.keyCode, event)
            }
        }
    }

    override fun closeConnection() {
        closed = true
        tail.reset(null)
        show()
        super.closeConnection()
    }
}
