package org.n2t.android

// The timer and manual retry both claim the pending retry on the UI thread.
internal class ViewerRetry {
    var deadline: Long? = null
        private set

    fun schedule(at: Long) {
        deadline = at
    }

    fun take(): Boolean {
        if (deadline == null) return false
        deadline = null
        return true
    }

    fun cancel() {
        deadline = null
    }
}
