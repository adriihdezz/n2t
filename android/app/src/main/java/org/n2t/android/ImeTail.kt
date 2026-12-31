package org.n2t.android

private const val MAX_BACKSPACES = 64
private const val MAX_TEXT = 16 * 1024 * 1024

// The remote cursor can only edit a suffix. Keep the last accepted text separate
// from what the IME is still composing or changing inside a batch.
internal class ImeTail(private val edit: (Any, Int, Int, String) -> Boolean) {
    private var target: Any? = null
    private var backspaceTarget: Any? = null
    private var committed = ""
    private var staged: String? = null
    var text = ""
        private set
    private var depth = 0
    private var failed = false
    private var enter = false
    var needsRestart = false
        private set
    var trimmed = 0
        private set
    val inBatch get() = depth != 0

    fun reset(current: Any?) {
        target = current
        backspaceTarget = current
        committed = ""
        staged = null
        text = ""
        failed = inBatch
        enter = false
    }

    fun verify(current: Any?, local: CharSequence, pending: Boolean): Boolean {
        if (needsRestart) return false
        if (current !== target) {
            needsRestart = pending || inBatch
            reset(if (needsRestart) null else current)
            // A read can discard stale history, but cannot authorize a blind Backspace.
            backspaceTarget = null
            if (needsRestart) return false
        } else if (!text.contentEquals(local)) {
            reset(null)
            return false
        }
        return current != null && !failed
    }

    fun begin() { depth++ }

    fun end(composing: Boolean): Boolean {
        if (!inBatch) return false
        trimmed = 0
        depth--
        if (!inBatch) {
            val pending = staged
            staged = null
            if (failed) text = committed
            else if (!composing) finish()
            else if (pending != null) {
                // A keyboard can commit one word and start composing the next in one batch.
                val draft = text
                text = pending
                if (flush()) {
                    trimmed = pending.length - committed.length
                    text = draft.substring(trimmed)
                }
            }
            failed = false
            enter = false
        }
        return inBatch
    }

    fun reject(): Boolean {
        if (inBatch) failed = true
        return false
    }

    fun suffix(start: Int, end: Int): Boolean =
        end == text.length && start in 0..end &&
            (start == end || !text[start].isLowSurrogate())

    private fun truncate(start: Int) {
        text = text.substring(0, start)
        if (start < (staged?.length ?: 0)) {
            // Keep surviving staged text, but defer a bare deletion until autocorrect finishes.
            staged = text.takeUnless { committed.startsWith(it) }
        }
    }

    fun replace(start: Int, end: Int, value: String, cursor: Int, composing: Boolean): Boolean {
        val cursorAtEnd = cursor == 1 || cursor == 0 && value.isEmpty()
        if (failed || enter || !suffix(start, end) || !cursorAtEnd ||
            value.length > MAX_TEXT - start || !validText(value)) return reject()
        truncate(start)
        text += value
        return composing && value.isNotEmpty() || finish()
    }

    fun deleteKey(composingStart: Int): Boolean {
        if (text.isNotEmpty() || inBatch || composingStart >= 0)
            return delete(1, 0, true, composingStart)
        // Preserve the key's modifiers, but revalidate the same target as a surrounding delete.
        return edit(backspaceTarget ?: return false, 0, 0, "\b")
    }

    fun deleteSurroundingText(before: Int, after: Int, composingStart: Int): Boolean {
        if (before != 1 || after != 0 || composingStart >= 0 || inBatch || text != committed ||
            text.isNotEmpty() && safeDeletion(text.lastIndex))
            return delete(before, after, false, composingStart)

        // Let the remote editor decide how much one Backspace erases. Forget the uncertain suffix.
        val current = backspaceTarget ?: return false
        if (!edit(current, 1, 0, "")) return false
        reset(current)
        return true
    }

    fun delete(before: Int, after: Int, codePoints: Boolean, composingStart: Int): Boolean {
        if (failed || enter || before < 0 || after != 0 || before > text.length) return reject()
        val start = if (codePoints) {
            if (before > text.codePointCount(0, text.length)) return reject()
            text.offsetByCodePoints(text.length, -before)
        } else text.length - before
        if (!suffix(start, text.length) || text.codePointCount(start, text.length) > MAX_BACKSPACES)
            return reject()
        truncate(start)
        // A batched delete can be the first half of a composing replacement.
        return inBatch || composingStart in 0 until start || finish()
    }

    fun action(): Boolean {
        if (enter) return reject()
        enter = true
        return finish()
    }

    fun finish(): Boolean {
        if (failed) return false
        if (inBatch) {
            staged = text
            return true
        }
        val sendEnter = enter
        enter = false
        if (!flush()) return false
        if (!sendEnter) return true
        // A standalone newline maps to Enter. Appending it to text would paste it.
        val current = target ?: return false
        if (!edit(current, 0, 0, "\n")) return false
        reset(current)
        return true
    }

    // Backspace may erase a grapheme or a code point. Check the left boundary too.
    private fun safeDeletion(start: Int) =
        (maxOf(0, start - 1) until committed.length).all { committed[it] in ' '..'~' }

    private fun flush(): Boolean {
        if (text == committed) return true
        // commonPrefixWith never splits a surrogate pair.
        val start = committed.commonPrefixWith(text).length
        val before = committed.length - start
        val value = text.substring(start)
        val current = target
        if (current == null || before != 0 && !safeDeletion(start) || !edit(current, before, 0, value)) {
            text = committed
            return false
        }
        backspaceTarget = current
        val count = text.codePointCount(0, text.length)
        val cut = if (count > MAX_BACKSPACES) text.offsetByCodePoints(text.length, -MAX_BACKSPACES) else 0
        text = text.substring(cut).takeUnless { it.any(Char::isISOControl) }.orEmpty()
        committed = text
        return true
    }

    private fun validText(value: String): Boolean {
        var i = 0
        while (i < value.length) {
            val c = value[i++]
            if (c == '\u0000' || c.isLowSurrogate()) return false
            if (c.isHighSurrogate() && (i == value.length || !value[i++].isLowSurrogate())) return false
        }
        return true
    }
}
