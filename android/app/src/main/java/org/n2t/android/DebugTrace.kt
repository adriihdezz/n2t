package org.n2t.android

import android.os.Build
import android.os.Trace

internal inline fun <T> debugTrace(name: String, block: () -> T): T {
    // On API 28 beginSection itself checks whether app tracing is enabled.
    if (!BuildConfig.DEBUG || (Build.VERSION.SDK_INT >= 29 && !Trace.isEnabled())) return block()
    Trace.beginSection(name)
    try {
        return block()
    } finally {
        Trace.endSection()
    }
}
