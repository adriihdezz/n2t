package org.n2t.android

import android.os.Bundle
import android.os.Process
import android.os.SystemClock
import android.system.Os
import android.system.OsConstants
import android.view.WindowManager
import android.view.inputmethod.EditorInfo
import androidx.activity.ComponentActivity
import androidx.test.core.app.ActivityScenario
import androidx.test.platform.app.InstrumentationRegistry
import org.json.JSONArray
import org.junit.Assume.assumeTrue
import org.junit.Before
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TestName
import java.util.concurrent.CompletableFuture
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit

private const val WARMUPS = 20
private const val SCORED = 100
private val stages = listOf("ime", "enqueue", "dequeue", "sent", "flush", "receive", "draw",
    "commit", "present", "lock", "locked", "render", "rendered", "unlock", "unlocked", "post")

private class Sample(val id: Int) {
    val done = CountDownLatch(1)
    val ns = LongArray(stages.size)
    var duplicates = 0
    var miss = false

    fun record(stage: String, time: Long) {
        if (stage == "duplicate") {
            duplicates++
            return
        }
        val index = stages.indexOf(stage)
        if (stage == "post" && ns[index] != 0L) duplicates++
        else ns[index] = time
        if (stage == "post") done.countDown()
    }

    val valid get() = !miss && ns.all { it != 0L } && (1..ns.lastIndex).all { ns[it - 1] <= ns[it] }
}

class TypingLatencyTest {
    @get:Rule val name = TestName()
    private val args = InstrumentationRegistry.getArguments()
    private val instrumentation = InstrumentationRegistry.getInstrumentation()
    private val directory get() = instrumentation.targetContext.noBackupFilesDir

    @Before fun explicitRunOnly() {
        assumeTrue(BuildConfig.DEBUG && BuildConfig.APPLICATION_ID == "org.n2t.android" &&
            args.getString("round5") == "yes" && args.getString("class") == "${javaClass.name}#${name.methodName}")
    }

    private fun status(key: String, value: String) {
        instrumentation.sendStatus(2, Bundle().apply { putString(key, value) })
    }

    @Test fun publicKey() = status("publicKey", SshTransport.publicKey(directory))

    private fun profiles(): List<HostProfile> {
        val file = directory.resolve("n2t-round5.json")
        val stat = Os.lstat(file.path)
        check(OsConstants.S_ISREG(stat.st_mode) && stat.st_uid == Process.myUid() &&
            stat.st_mode and 0x1ff == 0x180 && stat.st_size in 1..8192)
        // JSONException can include the entire input, including pairing credentials.
        return try {
            val rows = JSONArray(file.readText())
            require(rows.length() in 1..2)
            List(rows.length()) { i ->
                val row = rows.getJSONObject(i)
                val id = row.getString("name")
                val host = row.getString("host")
                val port = row.getInt("port")
                when (id) {
                    "r5-tcp" -> HostProfile(id, host, port, row.getString("pin"), row.getString("psk"))
                    "r5-ssh" -> HostProfile(id, host, port, "", "", row.getString("sshUser"), row.getString("sshHostKey"))
                    else -> error("Unknown fixture")
                }
            }.also { require(it.distinctBy(HostProfile::name).size == it.size) }
        } catch (_: Exception) {
            error("Invalid round 5 fixture file")
        }
    }

    @Test fun addDemoProfiles() {
        val demo = profiles()
        val store = HostProfiles(directory)
        val saved = store.load()
        check(saved.none { p -> demo.any { p.name == it.name || p.sameEndpoint(it) } })
        store.save(saved, saved + demo)
    }

    @Test fun removeDemoProfiles() {
        val demo = profiles()
        val store = HostProfiles(directory)
        val saved = store.load()
        check(demo.all { entry -> saved.singleOrNull { it.name == entry.name } == entry })
        store.save(saved, saved - demo.toSet())
    }

    private fun session(profile: HostProfile): NativeClient.SessionRow {
        val reply = CompletableFuture<List<NativeClient.SessionRow>>()
        val cancel = NativeClient.listSessions(profile, directory) {
            reply.complete(it.getOrNull().orEmpty())
        }
        try {
            return checkNotNull(reply.get(30, TimeUnit.SECONDS).singleOrNull { it.name == "r5-echo" }) {
                "Expected one standalone r5-echo session"
            }
        } finally {
            cancel()
        }
    }

    @Test fun trial() {
        val mode = args.getString("mode")
        require(mode in listOf("tcp", "ssh", "managed"))
        val trial = requireNotNull(args.getString("trial")?.toIntOrNull()).also { require(it > 0) }
        val profile = profiles().single { it.name == if (mode == "tcp") "r5-tcp" else "r5-ssh" }
        val session = if (mode == "managed") null else session(profile)
        ActivityScenario.launch(ComponentActivity::class.java).use { activity ->
            lateinit var viewer: ViewerSurface
            activity.onActivity {
                it.window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
                it.window.setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_STATE_ALWAYS_HIDDEN)
                viewer = ViewerSurface(it) { _, _ -> }
                viewer.probeMarker = "N2T000X"
                it.setContentView(viewer)
                viewer.requestFocus()
            }
            val client = viewer.client
            fun await(label: String, ready: () -> Boolean) {
                val deadline = SystemClock.elapsedRealtime() + 30_000
                var ok = false
                while (!ok) {
                    activity.onActivity {
                        check(client.viewerPhase != NativeClient.ViewerPhase.ERROR) { "Connection failed during $label" }
                        ok = ready()
                    }
                    check(SystemClock.elapsedRealtime() < deadline) { "Timed out waiting for $label" }
                    if (!ok) SystemClock.sleep(25)
                }
            }
            try {
                await("surface") { viewer.hasWindowFocus() && viewer.hasFocus() && viewer.viewport.ready }
                activity.onActivity {
                    viewer.updateFocus(true, true)
                    if (session != null) client.connect(profile, directory, session)
                    else client.connectDesktop(profile, directory)
                }
                var key: MobileKey? = null
                if (session == null) {
                    await("workspace") { client.mobileState != null }
                    activity.onActivity {
                        val state = checkNotNull(client.mobileState)
                        key = checkNotNull(state.sessions.singleOrNull { it.name == "r5-managed" }).key
                        // NativeClient resumes the last selected tab on the initial snapshot.
                        if (state.selected != key && client.mobileGroups.selected?.key != key)
                            check(client.mobileCommand(MobileAction.OPEN, key))
                    }
                }
                await("writable echo fixture") {
                    client.mobileState?.selected == key && viewer.markerVisible && viewer.imeTarget() != null
                }
                viewer.probeMarker = null
                measure(activity, viewer, key, "mode=$mode trial=$trial")
            } finally {
                activity.onActivity {
                    viewer.surfaceObserver = null
                    client.typingObserver = null
                    client.stop()
                }
            }
        }
    }

    private fun measure(activity: ActivityScenario<ComponentActivity>, viewer: ViewerSurface,
                        key: MobileKey?, label: String) {
        val client = viewer.client
        val samples = List(WARMUPS + SCORED) { Sample(it + 1) }
        var presenting: Sample? = null
        client.typingObserver = { stage, marker, time ->
            val sample = samples[marker - 1]
            if (stage == "present") presenting = sample
            if (stage == "post") presenting = null
            sample.record(stage, time)
        }
        viewer.surfaceObserver = { stage, time -> presenting?.record(stage, time) }
        lateinit var input: ViewerInputConnection
        lateinit var target: Any
        activity.onActivity {
            target = checkNotNull(viewer.imeTarget())
            input = viewer.onCreateInputConnection(EditorInfo())
        }
        var attempted = 0
        for (sample in samples) {
            val digits = sample.id.toString().padStart(3, '0')
            var accepted = false
            activity.onActivity {
                if (client.mobileState?.selected == key && viewer.imeTarget() === target) {
                    client.armTypingProbe(sample.id, "N2T${digits}X")
                    sample.record("ime", System.nanoTime())
                    accepted = input.commitText(digits, 1)
                }
            }
            attempted++
            // Do not send a second input when the first echo is still outstanding.
            if (!accepted || !sample.done.await(3, TimeUnit.SECONDS)) {
                sample.miss = true
                break
            }
        }
        client.typingObserver = null
        viewer.surfaceObserver = null
        report(label, samples.take(attempted))
    }

    private fun report(label: String, samples: List<Sample>) {
        fun emit(line: String) = status("typing", "$label $line")
        emit("stages_ns=${stages.joinToString(",")}")
        for (s in samples) {
            val phase = if (s.id <= WARMUPS) "warmup" else "scored"
            val result = if (s.miss) "miss" else if (!s.valid) "invalid" else "ok"
            emit("phase=$phase marker=${s.id} result=$result duplicates=${s.duplicates} ns=${s.ns.joinToString(",")}")
        }
        val scored = samples.drop(WARMUPS).filter { it.valid }
        emit("attempted=${samples.size} warmups=${minOf(WARMUPS, samples.size)} scored=${scored.size} " +
            "misses=${samples.count { it.miss }} invalid=${samples.count { !it.miss && !it.valid }} " +
            "duplicates=${samples.sumOf { it.duplicates }}")
        fun distribution(from: String, to: String) {
            val a = stages.indexOf(from)
            val b = stages.indexOf(to)
            val times = scored.map { it.ns[b] - it.ns[a] }.sorted()
            fun ms(p: Int) = times[(times.size * p - 1) / 100] / 1e6
            emit("metric=${from}_to_$to n=${times.size} p50_ms=${ms(50)} p95_ms=${ms(95)} p99_ms=${ms(99)}")
        }
        if (scored.isNotEmpty()) {
            stages.zipWithNext(::distribution)
            distribution("ime", "unlocked")
            distribution("ime", "post")
            distribution("enqueue", "post")
        }
        check(scored.size == SCORED && samples.all { it.valid }) { "Incomplete typing trial" }
        check(samples.all { it.duplicates == 0 }) { "Duplicate typing marker" }
    }
}
