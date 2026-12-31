package org.n2t.android

import java.io.IOException
import java.security.MessageDigest
import java.util.zip.ZipFile

private const val MAX_NATIVE_BYTES = 64L * 1024 * 1024
private val release = Regex("[A-Za-z0-9._+-]{1,128}")

// Use the packaged library's build fingerprint even if JNI cannot load.
internal fun nativeIdentity(apk: String, abis: Array<String>): String = try {
    ZipFile(apk).use { zip ->
        val entry = abis.firstNotNullOfOrNull { zip.getEntry("lib/$it/libn2t_android.so") }
            ?: return "unavailable"
        if (entry.size !in 1..MAX_NATIVE_BYTES) return "unavailable"
        val digest = MessageDigest.getInstance("SHA-256")
        zip.getInputStream(entry).use { input ->
            val buffer = ByteArray(16384)
            var remaining = entry.size
            while (true) {
                val count = input.read(buffer)
                if (count < 0) break
                remaining -= count
                if (remaining < 0) return "unavailable"
                digest.update(buffer, 0, count)
            }
            if (remaining != 0L) return "unavailable"
        }
        "${entry.name.split('/')[1]} · SHA-256 ${digest.digest().toHexString(0, 8)}"
    }
} catch (_: IOException) {
    "unavailable"
} catch (_: SecurityException) {
    "unavailable"
}

internal fun androidReport(native: String, android: String, api: Int, kernel: String?,
                           width: Int, height: Int, density: Int,
                           trackpad: Boolean, scale: ScalePreset, timing: String? = null) = buildString {
    appendLine("## Steps to reproduce")
    appendLine("1. ")
    appendLine("\n## Expected behavior\n")
    appendLine("## Actual behavior\n")
    appendLine("## Environment")
    appendLine("- n2t Android ${BuildConfig.VERSION_NAME} (${BuildConfig.VERSION_CODE}, ${BuildConfig.BUILD_TYPE})")
    appendLine("- Native library $native")
    appendLine("- Protocol ${BuildConfig.NATIVE_PROTOCOL}")
    appendLine("- OS Android ${android.takeIf(release::matches) ?: "unavailable"} (API $api)")
    appendLine("- Kernel ${kernel?.takeIf(release::matches) ?: "unavailable"}")
    appendLine("- Display ${width}×$height px, $density dpi")
    appendLine("- Input ${if (trackpad) "Trackpad" else "Touch"}, scale ${scale.name.lowercase()}")
    if (!timing.isNullOrBlank()) {
        appendLine("\n## Timing estimates")
        appendLine(timing)
    }
}
