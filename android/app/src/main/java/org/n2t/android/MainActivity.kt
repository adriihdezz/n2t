package org.n2t.android

import android.app.Activity
import android.app.AlertDialog
import android.content.ClipData
import android.content.ClipboardManager
import android.content.Intent
import android.content.res.Configuration
import android.graphics.Color
import android.graphics.Typeface
import android.graphics.drawable.ColorDrawable
import android.graphics.drawable.InsetDrawable
import android.graphics.drawable.LayerDrawable
import android.os.Build
import android.os.Bundle
import android.os.SystemClock
import android.text.InputType
import android.text.TextUtils
import android.view.Gravity
import android.view.MotionEvent
import android.view.View
import android.view.ViewGroup
import android.view.ViewGroup.LayoutParams.MATCH_PARENT
import android.view.ViewGroup.LayoutParams.WRAP_CONTENT
import android.view.WindowInsets
import android.view.WindowManager
import android.view.inputmethod.EditorInfo
import android.view.inputmethod.InputMethodManager
import android.widget.BaseAdapter
import android.widget.CheckBox
import android.widget.EditText
import android.widget.FrameLayout
import android.widget.HorizontalScrollView
import android.widget.LinearLayout
import android.widget.ListView
import android.widget.ScrollView
import android.widget.TextView
import com.google.zxing.client.android.Intents
import com.journeyapps.barcodescanner.ScanOptions
import java.util.concurrent.Executors
import kotlin.concurrent.thread

class MainActivity : Activity() {
    private companion object {
        const val SCAN_PAIR = 1
        const val PASSWORD = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_VARIATION_PASSWORD
        val placeholderPin = Regex("""SHA256:(.)\1{42}""")
        val profileIO = Executors.newSingleThreadExecutor()
    }

    private val ui by lazy { N2tTheme(this) }
    private val preferences by lazy { getSharedPreferences("viewer", MODE_PRIVATE) }
    private var lastUsed: Int
        get() = preferences.getInt("lastUsed", -1)
        set(value) { preferences.edit().putInt("lastUsed", value).apply() }
    private val storage by lazy { HostProfiles(noBackupFilesDir) }
    private var profiles = emptyList<HostProfile>()
    private var cancelDiscovery: (() -> Unit)? = null
    private var backToHosts = false
    private lateinit var screen: FrameLayout
    private var sheet: N2tTheme.Sheet? = null
    private var viewer: Viewer? = null
    private var resumed = false
    private var pendingPaste: ViewerSurface? = null

    override fun onCreate(state: Bundle?) {
        super.onCreate(state)
        window.addFlags(WindowManager.LayoutParams.FLAG_SECURE)
        screen = FrameLayout(this).apply {
            setBackgroundColor(ui.bg)
            isSaveFromParentEnabled = false
            importantForAutofill = View.IMPORTANT_FOR_AUTOFILL_NO_EXCLUDE_DESCENDANTS
            if (Build.VERSION.SDK_INT >= 29) {
                importantForContentCapture = View.IMPORTANT_FOR_CONTENT_CAPTURE_NO_EXCLUDE_DESCENDANTS
            }
            if (Build.VERSION.SDK_INT >= 30) {
                @Suppress("DEPRECATION")
                if (Build.VERSION.SDK_INT < 35) window.setDecorFitsSystemWindows(false)
                setOnApplyWindowInsetsListener { view, insets ->
                    val bars = insets.getInsets(WindowInsets.Type.systemBars() or
                        WindowInsets.Type.displayCutout() or WindowInsets.Type.ime())
                    view.setPadding(bars.left, bars.top, bars.right, bars.bottom)
                    viewer?.showKeys(insets.isVisible(WindowInsets.Type.ime()))
                    insets
                }
            } else {
                fitsSystemWindows = true
                // Legacy decor can consume insets before they reach the content view.
                viewTreeObserver.addOnGlobalLayoutListener { viewer?.showKeys(keyboardVisible()) }
            }
        }
        setContentView(screen)
        if (Build.VERSION.SDK_INT >= 33) {
            onBackInvokedDispatcher.registerOnBackInvokedCallback(
                android.window.OnBackInvokedDispatcher.PRIORITY_DEFAULT, ::back)
        }
        loadHosts()
    }

    private fun keyboard() = getSystemService(InputMethodManager::class.java)!!

    private fun page(title: String? = null, list: ListView? = null): LinearLayout {
        cancelDiscovery?.invoke()
        cancelDiscovery = null
        stopViewer()
        backToHosts = true
        screen.removeAllViews()
        val margin = ui.dp(16)
        val form = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(margin, margin, margin, if (list == null) margin else ui.dp(6))
        }
        if (list == null) screen.addView(ScrollView(this).apply { addView(form) })
        else {
            list.addHeaderView(form, null, false)
            screen.addView(list)
        }
        if (title != null) form.heading(title)
        return form
    }

    private fun TextView.oneLine() = apply {
        setSingleLine()
        ellipsize = TextUtils.TruncateAt.END
    }

    private fun LinearLayout.heading(value: String) {
        addView(ui.label(value, 24f, ui.strong, bold = true).oneLine().apply {
            isAccessibilityHeading = true
            setPadding(0, ui.dp(6), 0, ui.dp(8))
        })
    }

    private fun LinearLayout.label(value: String) = ui.label(value).apply {
        setPadding(0, ui.dp(5), 0, ui.dp(5))
        this@label.addView(this)
    }

    private fun LinearLayout.status(message: String = "") = label(message).apply {
        accessibilityLiveRegion = View.ACCESSIBILITY_LIVE_REGION_POLITE
        setTextColor(ui.sand)
    }

    private fun spaced(width: Int = MATCH_PARENT, top: Int = 10, start: Int = 0) =
        LinearLayout.LayoutParams(width, WRAP_CONTENT).apply {
            topMargin = ui.dp(top)
            marginStart = ui.dp(start)
        }

    private fun remaining() = LinearLayout.LayoutParams(0, WRAP_CONTENT, 1f)

    private fun LinearLayout.action(value: String, primary: Boolean = false, click: () -> Unit) =
        ui.button(value, primary).apply {
            setOnClickListener { click() }
            this@action.addView(this, spaced())
        }

    private fun showSheet(title: String, actions: N2tTheme.Sheet.() -> Unit) {
        sheet?.dismiss()
        sheet = ui.Sheet(title).apply {
            actions()
            setOnDismissListener { if (sheet === this) sheet = null }
            show()
        }
    }

    private fun confirm(message: String, button: String, accept: () -> Unit) {
        AlertDialog.Builder(this).setMessage(message)
            .setNegativeButton("Cancel", null)
            .setPositiveButton(button) { _, _ -> accept() }
            .create().apply {
                window?.addFlags(WindowManager.LayoutParams.FLAG_SECURE)
                show()
            }
    }

    private fun loadHosts() = accessProfiles("Loading hosts…", { storage.load() }) { showHosts() }

    private fun accessProfiles(
        message: String, operation: () -> List<HostProfile>, done: () -> Unit
    ) {
        page(message)
        backToHosts = false
        profileIO.execute {
            val result = runCatching(operation)
            runOnUiThread {
                if (isDestroyed || isFinishing) return@runOnUiThread
                result.onSuccess {
                    profiles = it
                    done()
                }.onFailure {
                    val form = page("Could not access saved hosts")
                    backToHosts = false
                    form.label("Try reloading first. If the device key or data is invalid, erase saved hosts and enroll again.")
                    form.action("Reload", primary = true) { loadHosts() }
                    form.action("Erase and re-enroll") {
                        confirm("Erase all saved hosts, pins and PSKs from this device?", "Erase") {
                            accessProfiles("Erasing hosts…", { storage.reset(); emptyList() }) {
                                lastUsed = -1
                                editHost()
                            }
                        }
                    }
                }
            }
        }
    }

    private fun saveHosts(updated: List<HostProfile>, done: () -> Unit) {
        val previous = profiles
        accessProfiles("Saving hosts…", {
            storage.save(previous, updated)
            updated
        }, done)
    }

    private fun showHosts(message: String = "") {
        keyboard().hideSoftInputFromWindow(screen.windowToken, 0)
        val form = page()
        backToHosts = false
        val header = LinearLayout(this).apply { gravity = Gravity.CENTER_VERTICAL }
        form.addView(header)
        header.addView(ui.wordmark(), LinearLayout.LayoutParams(0, ui.dp(32), 1f))
        form.setPadding(form.paddingLeft, form.paddingTop, form.paddingRight, ui.dp(88))
        screen.addView(ui.fab("Scan QR") {
            val scan = ScanOptions().setCaptureActivity(PairCaptureActivity::class.java)
                .setDesiredBarcodeFormats(ScanOptions.QR_CODE)
                .setBeepEnabled(false)
                .addExtra(Intents.Scan.SHOW_MISSING_CAMERA_PERMISSION_DIALOG, false)
            startActivityForResult(scan.createScanIntent(this), SCAN_PAIR)
        }, FrameLayout.LayoutParams(WRAP_CONTENT, ui.dp(48), Gravity.BOTTOM or Gravity.END).apply {
            marginEnd = ui.dp(20)
            bottomMargin = ui.dp(20)
        })
        val status = form.status(message).apply {
            if (message.isEmpty()) visibility = View.GONE
        }
        header.addView(ui.button("+").apply {
            textSize = 24f
            setPadding(0, 0, 0, 0)
            contentDescription = "Add host"
            onTap {
                showSheet("Add host") {
                    item("Paste QR") { pasteQr() }
                    item("Add SSH host") { editHost(ssh = true) }
                    item("Add TCP host") { editHost() }
                    item("Copy device SSH key") {
                        status.visibility = View.VISIBLE
                        loadPublicKey(status) { status.text = copyPublicKey(it) }
                    }
                }
            }
        }, spaced(ui.dp(48), top = 0, start = 10))
        form.addView(ui.label("Hosts", 22f, ui.strong, bold = true).apply {
            isAccessibilityHeading = true
        }, spaced(top = 24))
        if (profiles.isEmpty()) {
            val empty = form.fields().apply {
                layoutParams = spaced()
                background = ui.box()
                val pad = ui.dp(20)
                setPadding(pad, pad, pad, pad)
            }
            empty.addView(ui.label("Pair your first host", 18f, ui.sand, bold = true))
            empty.label("Scan a pairing QR code from your host. Use + to paste a pairing URI or add an SSH or TCP host manually.")
            empty.label("SSH opens a managed workspace. TCP lets you pick a standalone session.")
                .setTextColor(ui.muted)
        }
        // Keep the encrypted list in storage order for HostProfiles.save's stale-write check.
        val recent = profiles.getOrNull(lastUsed)
        if (recent != null) form.hostCard(recent, true)
        for (profile in profiles) if (profile !== recent) form.hostCard(profile, false)
    }

    private fun HostProfile.canOpenWorkspace() = sshHostKey != null && !placeholderPin.matches(sshHostKey)

    private fun LinearLayout.hostCard(profile: HostProfile, recent: Boolean) {
        val ssh = profile.sshUser != null
        val managed = profile.canOpenWorkspace()
        val transport = if (ssh) "SSH" else "TCP"
        val host = if (':' in profile.host && !profile.host.startsWith('[')) "[${profile.host}]" else profile.host
        val endpoint = profile.sshUser?.let { "$it@" }.orEmpty() + "$host:${profile.port}"
        val row = LinearLayout(context).apply {
            gravity = Gravity.CENTER_VERTICAL
            background = ui.box()
            setPadding(0, 0, ui.dp(6), 0)
        }
        addView(row, spaced())
        val main = LinearLayout(context).apply {
            orientation = LinearLayout.VERTICAL
            background = ui.interactive(Color.TRANSPARENT, Color.TRANSPARENT)
            val pad = ui.dp(15)
            setPadding(pad, pad, ui.dp(6), pad)
            isFocusable = true
            val action = when {
                managed -> "Open workspace on"
                ssh -> "Edit host"
                else -> "Browse standalone sessions on"
            }
            contentDescription = "$action ${profile.name}, $transport, $endpoint" + if (recent) ", Last used" else ""
            setOnClickListener {
                when {
                    managed -> openWorkspace(profile, ::showHosts)
                    ssh -> editHost(profile)
                    else -> discover(profile)
                }
            }
        }
        row.addView(main, remaining())
        val title = LinearLayout(context).apply { gravity = Gravity.CENTER_VERTICAL }
        main.addView(title)
        title.addView(ui.label(profile.name, 18f, ui.strong, bold = true).oneLine(), remaining())
        fun badge(value: String, color: Int) = title.addView(ui.label(value, 12f, color, bold = true).apply {
            background = ui.box(ui.canvas, ui.borderStrong, 8)
            setPadding(ui.dp(8), ui.dp(3), ui.dp(8), ui.dp(3))
        }, spaced(WRAP_CONTENT, top = 0, start = 8))
        if (recent) badge("Last used", ui.strong)
        badge(transport, if (ssh) ui.rose else ui.sand)
        main.addView(ui.label(endpoint, 13f, ui.muted).oneLine().apply {
            typeface = Typeface.MONOSPACE
            ellipsize = TextUtils.TruncateAt.MIDDLE
        }, spaced(top = 6))
        if (ssh && !managed) main.label("Verify SSH fingerprint").setTextColor(ui.sand)
        row.addView(ui.button("⋯", compact = true).apply {
            textSize = 22f
            contentDescription = "More actions for ${profile.name}"
            onTap {
                showSheet(profile.name) {
                    item("Standalone sessions") { discover(profile) }
                    item("Edit host") { editHost(profile) }
                    item("Delete host", ui.rose) { deleteHost(profile) }
                }
            }
        }, ui.dp(48), WRAP_CONTENT)
    }

    override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?) {
        super.onActivityResult(requestCode, resultCode, data)
        if (requestCode != SCAN_PAIR || data == null) return
        if (data.getBooleanExtra(Intents.Scan.MISSING_CAMERA_PERMISSION, false)) {
            pasteQr("Camera permission denied. You can paste the pairing URI instead.")
        } else if (resultCode == RESULT_OK && data.getStringExtra(Intents.Scan.RESULT_FORMAT) == ScanOptions.QR_CODE) {
            reviewQr(data.getStringExtra(Intents.Scan.RESULT).orEmpty())
        }
    }

    private fun pasteQr(message: String = "") {
        val form = page("Paste QR")
        if (message.isNotEmpty()) form.label(message)
        val input = form.field("Pairing URI", type = PASSWORD)
        form.action("Review", primary = true) {
            val uri = input.text.toString()
            input.text.clear()
            keyboard().hideSoftInputFromWindow(screen.windowToken, 0)
            reviewQr(uri)
        }
        form.action("Cancel") { showHosts() }
    }

    private fun LinearLayout.identity(value: String) {
        addView(ui.label(value, 14f, ui.strong).apply {
            typeface = Typeface.MONOSPACE
            background = ui.box(ui.canvas, ui.borderStrong, 12)
            val pad = ui.dp(14)
            setPadding(pad, pad, pad, pad)
        }, spaced())
    }

    private fun loadPublicKey(status: TextView, ready: (String) -> Unit) {
        status.text = "Loading SSH public key…"
        profileIO.execute {
            val result = runCatching { SshTransport.publicKey(noBackupFilesDir) }
            runOnUiThread {
                if (isDestroyed || isFinishing || !status.isAttachedToWindow) return@runOnUiThread
                result.onSuccess(ready).onFailure {
                    status.text = "Could not load the SSH public key. Unlock the device and try again."
                }
            }
        }
    }

    private fun copyPublicKey(publicKey: String) = try {
        val clipboard = checkNotNull(getSystemService(ClipboardManager::class.java))
        clipboard.setPrimaryClip(ClipData.newPlainText("SSH public key", publicKey))
        "Public key copied"
    } catch (_: RuntimeException) {
        "Could not copy the public key."
    }

    private fun LinearLayout.sshPublicKey() {
        val section = fields().apply {
            layoutParams = spaced()
            background = ui.box()
            setPadding(ui.dp(14), ui.dp(8), ui.dp(14), ui.dp(8))
        }
        section.label("Add this device’s public key to ~/.ssh/authorized_keys on the host.")
        val key = section.label("").apply {
            typeface = Typeface.MONOSPACE
            textSize = 13f
            setTextColor(ui.muted)
        }
        loadPublicKey(key) { publicKey ->
            key.text = publicKey
            val status = section.status().apply { visibility = View.GONE }
            section.addView(ui.button("Copy SSH public key", compact = true, color = ui.rose).apply {
                setOnClickListener {
                    status.visibility = View.VISIBLE
                    status.text = copyPublicKey(publicKey)
                }
            }, WRAP_CONTENT, WRAP_CONTENT)
        }
    }

    private fun reviewQr(input: String) {
        val pair: PairUri
        val incoming = try {
            pair = PairUri.parse(input)
            when (pair) {
                is PairUri.Tcp -> HostProfile(pair.host, pair.host, pair.port, pair.pin, pair.psk)
                is PairUri.Ssh -> HostProfile(pair.host, pair.host, pair.port, "", "", pair.user, pair.hostKey)
            }
        } catch (_: IllegalArgumentException) {
            pasteQr("Invalid or unsupported pairing QR. Nothing saved.")
            return
        }
        val matches = profiles.filter(incoming::sameEndpoint)
        val editor = page("Review pairing")
        val form = editor.fields()
        val credentials = if (incoming.sshUser == null) "TCP server pin\n${incoming.pin}"
            else "SSH user · ${incoming.sshUser}\nHost key fingerprint\n${incoming.sshHostKey}"
        form.identity("Host · ${incoming.host}\nPort · ${incoming.port}\n$credentials")
        if (matches.size > 1) {
            form.label("Several saved profiles match this address. Resolve duplicates before importing.")
            form.action("Hosts") { showHosts() }
            return
        }
        val saved = matches.singleOrNull()
        val profile = saved?.let { incoming.copy(name = it.name) } ?: incoming
        if (saved != null) form.identity("Saved identity for ${saved.name}\n${saved.sshHostKey ?: saved.pin}")
        form.label("Verify the identity through a trusted channel before saving.")
        val enrollment = (pair as? PairUri.Ssh)?.enrollment
        if (enrollment != null) {
            form.label("Pairing authorizes this device’s SSH key on the host and opens a managed workspace.")
        } else if (profile.sshUser != null) form.sshPublicKey()
        val status = form.status()
        form.action(if (enrollment != null) "Pair & Connect" else "Verify and save", primary = true) {
            when {
                profile.sshUser != null -> form.reviewSsh(profile, saved, status, enrollment)
                saved == null -> form.verifyAndSave(profile, null, status)
                else -> confirm("Replace the saved credentials for ${saved.name}?", "Replace") {
                    form.verifyAndSave(profile, saved, status)
                }
            }
        }
        editor.action("Cancel") { showHosts() }
    }

    private fun LinearLayout.fields() = LinearLayout(context).apply {
        orientation = LinearLayout.VERTICAL
        this@fields.addView(this)
    }

    private fun LinearLayout.field(label: String, value: String = "", type: Int = InputType.TYPE_CLASS_TEXT or
        InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS) = EditText(context).apply {
        hint = label
        contentDescription = label
        isSaveEnabled = false
        setSingleLine()
        inputType = type
        imeOptions = EditorInfo.IME_FLAG_NO_PERSONALIZED_LEARNING or EditorInfo.IME_FLAG_NO_EXTRACT_UI
        backgroundTintList = null
        background = ui.interactive(ui.canvas, ui.borderStrong, 12)
        setTextColor(ui.strong)
        setHintTextColor(ui.muted)
        textSize = 15f
        minimumHeight = ui.dp(52)
        setPadding(ui.dp(14), ui.dp(10), ui.dp(14), ui.dp(10))
        setText(value)
        this@field.addView(this, spaced())
    }

    private fun editHost(saved: HostProfile? = null, ssh: Boolean = saved?.sshUser != null) {
        val transport = if (ssh) "SSH" else "TCP"
        val editor = page(if (saved == null) "Add $transport host" else "Edit $transport host")
        val form = editor.fields()
        val name = form.field("Profile name (optional)", saved?.name.orEmpty())
        val host = form.field("Host", saved?.host.orEmpty())
        val port = form.field("Port", (saved?.port ?: if (ssh) 22 else 7420).toString(), InputType.TYPE_CLASS_NUMBER)
        val login = if (ssh) form.field("SSH user", saved?.sshUser.orEmpty()) else null
        val psk = if (ssh) null else form.field(
            if (saved == null) "PSK (64 hex digits)" else "New PSK (blank keeps saved PSK)",
            type = PASSWORD)
        val savedPin = saved?.let { it.sshHostKey ?: it.pin }
        if (savedPin != null) form.identity("Saved $transport pin\n$savedPin")
        val replace = CheckBox(this).apply {
            text = "Replace $transport pin"
            setTextColor(ui.text)
            minimumHeight = ui.dp(48)
            isSaveEnabled = false
            if (saved != null) form.addView(this)
        }
        val instructions = form.label(if (ssh) "Get the SSH host key fingerprint through a trusted channel."
            else "Verify the server public key through a trusted channel before entering it here.")
        val pin = form.field(if (ssh) "SSH host key fingerprint (SHA256:…)" else "Verified server pin (64 hex digits)")
        if (saved != null) {
            instructions.visibility = View.GONE
            pin.visibility = View.GONE
            replace.setOnCheckedChangeListener { _, checked ->
                instructions.visibility = if (checked) View.VISIBLE else View.GONE
                pin.visibility = instructions.visibility
                pin.text.clear()
            }
        }
        if (ssh) form.sshPublicKey()
        val status = form.status()
        form.action("Verify and save", primary = true) {
            val address = host.text.toString().trim()
            val title = name.text.toString().trim().ifEmpty { address }
            val number = port.text.toString().toIntOrNull()
            val key = if (savedPin == null || replace.isChecked) pin.text.toString().trim() else savedPin
            when {
                !HostProfile.validHost(address) -> host.error = "Enter a host name or IP address"
                !HostProfile.validName(title) -> name.error = "Enter a valid profile name"
                number == null || number !in 1..65535 -> port.error = "Use a port from 1 to 65535"
                login != null -> {
                    val user = login.text.toString().trim()
                    if (!HostProfile.validHost(user) || user.startsWith('-')) {
                        login.error = "Enter a valid SSH user"
                        return@action
                    }
                    val profile = try {
                        HostProfile(title, address, number, "", "", user, key)
                    } catch (_: IllegalArgumentException) {
                        pin.error = "Enter SHA256: followed by 43 base64 characters"
                        return@action
                    }
                    form.reviewSsh(profile, saved, status)
                }
                !HostProfile.hex.matches(key) -> pin.error = "Enter 64 hex digits"
                psk != null -> {
                    val secret = psk.text.toString().trim().ifEmpty { saved?.psk.orEmpty() }
                    if (!HostProfile.hex.matches(secret)) psk.error = "Enter 64 hex digits"
                    else form.verifyAndSave(HostProfile(title, address, number, key, secret), saved, status, psk)
                }
            }
        }
        if (saved != null) form.action("Delete host") { deleteHost(saved) }.setTextColor(ui.rose)
        editor.action("Cancel") { showHosts() }
    }

    private fun deleteHost(saved: HostProfile) {
        confirm("Delete this host and its credentials from this device?", "Delete") {
            val recent = profiles.getOrNull(lastUsed)
            saveHosts(profiles.filterNot { it === saved }) {
                lastUsed = profiles.indexOfFirst { it === recent }
                showHosts()
            }
        }
    }

    private fun saveProfile(profile: HostProfile, saved: HostProfile?, done: () -> Unit) {
        val updated = if (saved == null) profiles + profile
            else profiles.map { if (it === saved) profile else it }
        saveHosts(updated, done)
    }

    private fun LinearLayout.reviewSsh(profile: HostProfile, saved: HostProfile?, status: TextView,
                                       enrollment: PairUri.Enrollment? = null) {
        val fingerprint = requireNotNull(profile.sshHostKey)
        if (placeholderPin.matches(fingerprint)) {
            status.text = "Replace the placeholder with a verified SSH host key fingerprint. Nothing saved."
            return
        }
        if (profiles.any { it !== saved && profile.sameEndpoint(it) }) {
            status.text = "This SSH account already has a profile. Edit the existing profile instead."
            return
        }
        val previous = saved?.sshHostKey?.takeIf { it != fingerprint }
        if (enrollment != null && previous == null) {
            verifyAndSave(profile, saved, status, enrollment = enrollment)
            return
        }
        val savedLabel = previous?.let { "Saved fingerprint\n$it\n\n" }.orEmpty()
        confirm("Host · ${profile.host}\nPort · ${profile.port}\nSSH user · ${profile.sshUser}\n\n" +
            savedLabel + "Trust this SSH host key?\n$fingerprint\n\nVerify it through a trusted channel first.",
            if (previous != null) "Replace pin" else "Trust and verify") {
            verifyAndSave(profile, saved, status, enrollment = enrollment)
        }
    }

    private fun connectionHint(profile: HostProfile) = if (profile.sshUser == null)
        "Check the host, pin and PSK."
    else "Check the SSH host, user, host key fingerprint, authorized_keys and n2t bridge."

    private fun LinearLayout.verifyAndSave(
        profile: HostProfile, saved: HostProfile?, status: TextView, psk: EditText? = null,
        enrollment: PairUri.Enrollment? = null
    ) {
        fun setEditing(enabled: Boolean) {
            for (i in 0 until childCount) getChildAt(i).isEnabled = enabled
        }
        keyboard().hideSoftInputFromWindow(screen.windowToken, 0)
        status.text = if (enrollment == null) "Checking secure connection…" else "Pairing and verifying SSH login…"
        setEditing(false)
        if (profile.sshUser != null) {
            val setup = SshTransport.Setup()
            val client = enrollment?.let { EnrollClient(profile.host, it) }
            val cancel = {
                setup.close()
                runCatching { client?.close() }
                Unit
            }
            cancelDiscovery?.invoke()
            cancelDiscovery = cancel
            thread(name = "n2t-ssh-verify") {
                val result = runCatching {
                    setup.use { SshTransport.verifyLogin(profile, noBackupFilesDir, it, client) }
                }
                runOnUiThread {
                    if (cancelDiscovery !== cancel || isDestroyed || isFinishing || !status.isAttachedToWindow)
                        return@runOnUiThread
                    cancelDiscovery = null
                    result.onSuccess {
                        saveProfile(profile, saved) {
                            if (enrollment != null) openWorkspace(profile, ::showHosts) else showHosts()
                        }
                    }.onFailure {
                        setEditing(true)
                        val reason = when (it) {
                            is SshTransport.HostKeyMismatchException -> "SSH host key does not match the fingerprint. Verify it through a trusted channel."
                            is SshTransport.LoginException -> it.message
                            else -> "Could not verify SSH login. Unlock the device and try again."
                        }
                        status.text = "$reason Nothing saved."
                    }
                }
            }
            return
        }
        listSessions(profile) { result ->
            result.onSuccess { rows ->
                psk?.text?.clear()
                saveProfile(profile, saved) { showSessions(profile, rows) }
            }.onFailure {
                setEditing(true)
                status.text = "Could not verify the connection. ${connectionHint(profile)} Nothing saved."
            }
        }
    }

    private fun listSessions(profile: HostProfile, done: (Result<List<NativeClient.SessionRow>>) -> Unit) {
        cancelDiscovery = NativeClient.listSessions(profile, noBackupFilesDir) { result ->
            cancelDiscovery = null
            if (!isDestroyed && !isFinishing) done(result)
        }
    }

    private fun discover(profile: HostProfile, message: String = "") {
        val form = page(profile.name)
        if (message.isNotEmpty()) form.label(message)
        if (profile.sshUser != null && !profile.canOpenWorkspace()) {
            form.label("Replace the placeholder with a verified SSH host key fingerprint before connecting.")
            form.action("Edit host") { editHost(profile) }
            form.action("Hosts") { showHosts() }
            return
        }
        form.label("Loading standalone sessions…")
        form.action("Cancel") { showHosts() }
        listSessions(profile) { result ->
            showSessions(profile, result.getOrNull(), message)
        }
    }

    private inner class SessionCard : LinearLayout(this@MainActivity) {
        private val name = ui.label("", 17f, ui.strong, bold = true).oneLine()
        private val details = ui.label("", 14f, ui.muted).oneLine()

        init {
            orientation = LinearLayout.VERTICAL
            val side = ui.dp(16)
            val gap = ui.dp(5)
            background = InsetDrawable(ui.interactive(), side, gap, side, gap)
            setPadding(side * 2, side + gap, side * 2, side + gap)
            isScreenReaderFocusable = true
            addView(name)
            addView(details, spaced(top = 4))
        }

        fun bind(session: NativeClient.SessionRow) {
            val clients = if (session.clients == 1L) "1 client" else "${session.clients} clients"
            name.text = session.name.ifBlank { "Unnamed session" }
            details.text = "#${session.id} · $clients"
            contentDescription = "Open session ${name.text}, ${details.text}"
        }
    }

    private fun showSessions(profile: HostProfile, rows: List<NativeClient.SessionRow>?, message: String = "") {
        val list = ListView(this).apply {
            itemsCanFocus = true
            divider = null
        }
        val form = page("Standalone sessions", list)
        val header = LinearLayout(this).apply { gravity = Gravity.CENTER_VERTICAL }
        form.addView(header)
        header.addView(ui.label(profile.name, 16f, ui.sand).oneLine(), remaining())
        header.addView(ui.button("Refresh", compact = true).apply {
            setOnClickListener { discover(profile) }
        }, spaced(WRAP_CONTENT, top = 0, start = 6))
        header.addView(ui.button("Hosts", compact = true).apply {
            setOnClickListener { showHosts() }
        }, spaced(WRAP_CONTENT, top = 0, start = 6))
        if (message.isNotEmpty()) form.status(message)
        if (profile.canOpenWorkspace()) {
            form.action("Open workspace") {
                openWorkspace(profile) { showSessions(profile, rows, it) }
            }.contentDescription = "Open workspace on ${profile.name}"
        }
        if (rows == null) {
            form.label("Could not list sessions. ${connectionHint(profile)}")
            form.action("Edit host") { editHost(profile) }
        } else if (rows.isEmpty()) form.label("No standalone sessions running")
        val sessions = rows.orEmpty()
        list.adapter = object : BaseAdapter() {
            override fun getCount() = sessions.size
            override fun getItem(position: Int) = sessions[position]
            override fun getItemId(position: Int) = getItem(position).id
            override fun getView(position: Int, convertView: View?, parent: ViewGroup): View =
                (convertView as? SessionCard ?: SessionCard()).apply { bind(getItem(position)) }
        }
        list.setOnItemClickListener { parent, _, position, _ ->
            val session = parent.getItemAtPosition(position) as? NativeClient.SessionRow ?: return@setOnItemClickListener
            // Rediscovery would silently reconnect even after cancellation or an authentication failure.
            showViewer(profile, session) { showSessions(profile, rows, it) }
        }
    }

    private fun openWorkspace(profile: HostProfile, onFinished: (String) -> Unit) {
        showViewer(profile, null) { result ->
            val message = when (result) {
                "Disconnected" -> "Workspace disconnected."
                "Connection lost" -> "Workspace connection lost."
                "SSH host key does not match the saved fingerprint." -> result
                else -> "Workspace connection failed. Check the SSH host, fingerprint, authorized key and n2t desktop-stdio."
            }
            onFinished("${profile.name} · $message")
        }
    }

    private fun showViewer(profile: HostProfile, session: NativeClient.SessionRow?, onFinished: (String) -> Unit) {
        require(session != null || profile.canOpenWorkspace())
        stopViewer()
        screen.removeAllViews()
        val current = Viewer(profile, session, onFinished)
        viewer = current
        current.connect()
    }

    private fun stopViewer() {
        sheet?.dismiss()
        pendingPaste = null
        val current = viewer ?: return
        viewer = null
        current.stop()
    }

    private inner class Viewer(
        val profile: HostProfile, val session: NativeClient.SessionRow?, val onFinished: (String) -> Unit
    ) {
        private val column = LinearLayout(this@MainActivity).apply {
            orientation = LinearLayout.VERTICAL
            setBackgroundColor(ui.canvas)
        }
        private val header = LinearLayout(this@MainActivity).apply {
            gravity = Gravity.CENTER_VERTICAL
            setBackgroundColor(ui.surface)
            setPadding(ui.dp(12), 0, ui.dp(8), 0)
        }
        private val dot = View(this@MainActivity)
        private val status = ui.label("", 14f, ui.strong, bold = true).oneLine().apply {
            accessibilityLiveRegion = View.ACCESSIBILITY_LIVE_REGION_POLITE
            setPadding(ui.dp(8), 0, ui.dp(4), 0)
        }
        private val pill = ui.button("n2t", compact = true, color = ui.rose).apply {
            isFocusable = false
            onTap { if (attempts > 0) finishViewer("Disconnected") else controls() }
        }
        private val restore = ui.button("Restore", compact = true, color = ui.rose).apply {
            contentDescription = "Restore bars"
            isFocusable = false
            visibility = View.GONE
            onTap { hideBars(false) }
        }
        private lateinit var surface: ViewerSurface
        private val ctrl = ui.barToggle("Ctrl") { surface.ctrl = it }
        private val nav = navigation()
        private val keys = keybar()
        private val bottom = FrameLayout(this@MainActivity).apply {
            background = LayerDrawable(arrayOf(ColorDrawable(ui.surface), ColorDrawable(ui.border))).apply {
                setLayerHeight(1, 1)
                setLayerGravity(1, Gravity.TOP or Gravity.FILL_HORIZONTAL)
            }
            addView(nav)
            addView(keys)
        }
        private var connected = false
        private var attempts = 0
        private var retryAt = 0L
        private val retry = Runnable {
            if (viewer === this && resumed && !isDestroyed && !isFinishing && retryAt != 0L) connect()
        }

        init {
            screen.addView(column)
            column.addView(header)
            column.addView(bottom)
            showKeys(keyboardVisible())
            header.addView(dot, ui.dp(8), ui.dp(8))
            header.addView(status, remaining())
            header.addView(pill, WRAP_CONTENT, WRAP_CONTENT)
            screen.addView(restore, FrameLayout.LayoutParams(WRAP_CONTENT, WRAP_CONTENT, Gravity.TOP or Gravity.END).apply {
                marginEnd = ui.dp(8)
            })
            updateStatus("Connecting…")
        }

        fun resizeBars() {
            val landscape = resources.configuration.orientation == Configuration.ORIENTATION_LANDSCAPE
            val height = ui.dp(if (landscape) 36 else 48)
            for (bar in listOf(header, bottom, restore)) {
                bar.layoutParams.height = height
                bar.requestLayout()
            }
        }

        private fun hideBars(hide: Boolean) {
            header.visibility = if (hide) View.GONE else View.VISIBLE
            bottom.visibility = header.visibility
            restore.visibility = if (hide) View.VISIBLE else View.GONE
        }

        fun showKeys(visible: Boolean) {
            nav.visibility = if (visible) View.GONE else View.VISIBLE
            keys.visibility = if (visible) View.VISIBLE else View.GONE
            if (!visible) ctrl.isChecked = false
        }

        private fun keyboardButton() = ui.barButton("⌨", "Toggle keyboard") {
            if (keyboardVisible()) {
                keyboard().hideSoftInputFromWindow(surface.windowToken, 0)
            } else {
                surface.requestFocus()
                keyboard().showSoftInput(surface, InputMethodManager.SHOW_IMPLICIT)
            }
        }

        private fun navigation(): LinearLayout {
            val bar = object : LinearLayout(this@MainActivity) {
                private var swipe: TabSwipe? = null

                override fun onInterceptTouchEvent(event: MotionEvent): Boolean {
                    if (session != null) return false
                    if (event.flags and MotionEvent.FLAG_CANCELED != 0) {
                        swipe = null
                        return true
                    }
                    when (event.actionMasked) {
                        MotionEvent.ACTION_DOWN ->
                            swipe = TabSwipe(Cursor(event.x, event.y), resources.displayMetrics.density)
                        MotionEvent.ACTION_MOVE, MotionEvent.ACTION_UP -> {
                            val suffix = swipe?.update(Cursor(event.x, event.y)) ?: return false
                            surface.swipeTab(suffix)
                            return true // ViewGroup cancels the pressed button.
                        }
                        else -> swipe = null
                    }
                    return false
                }
            }
            fun add(button: View) {
                button.background = InsetDrawable(button.background, ui.dp(2), 0, ui.dp(2), 0)
                button.setPadding(ui.dp(3), 0, ui.dp(3), 0)
                bar.addView(button, LinearLayout.LayoutParams(0, MATCH_PARENT, 1f))
            }
            if (session == null) {
                add(ui.barButton("‹", "Previous tab") { surface.prevTab() })
                add(ui.barButton("›", "Next tab") { surface.nextTab() })
                add(ui.barButton("Tabs") { surface.openTabs() })
                add(ui.barButton("+", "New Tab") { surface.newTab() })
            }
            add(keyboardButton())
            if (session != null) {
                add(ui.barButton("Paste") { surface.pasteClipboard() })
                add(ui.barButton("1:1", "Reset Zoom") { surface.resetZoom() })
            }
            add(ui.barButton("⋯", "n2t controls") { controls() })
            return bar
        }

        private fun keybar(): LinearLayout {
            val row = LinearLayout(this@MainActivity)
            fun add(button: View) {
                row.addView(button, LinearLayout.LayoutParams(WRAP_CONTENT, MATCH_PARENT).apply {
                    marginStart = ui.dp(4)
                })
            }
            add(ui.barButton("Esc") { surface.key(41) })
            add(ctrl)
            add(ui.barButton("Tab") { surface.key(43) })
            add(ui.barButton("Leader") {
                if (session == null) surface.leader() else surface.key(44, 2)
            })
            add(ui.barButton("←", "Left arrow") { surface.key(80) })
            add(ui.barButton("↓", "Down arrow") { surface.key(81) })
            add(ui.barButton("↑", "Up arrow") { surface.key(82) })
            add(ui.barButton("→", "Right arrow") { surface.key(79) })
            add(ui.barButton("Paste") { surface.pasteClipboard() })
            return LinearLayout(this@MainActivity).apply {
                addView(keyboardButton(), WRAP_CONTENT, MATCH_PARENT)
                addView(HorizontalScrollView(this@MainActivity).apply {
                    isFocusable = false
                    isHorizontalScrollBarEnabled = false
                    addView(row, WRAP_CONTENT, MATCH_PARENT)
                }, MATCH_PARENT, MATCH_PARENT)
            }
        }

        private fun controls() = showSheet("n2t controls") {
            if (session == null) {
                item("New Tab") { surface.newTab() }
                item("Tabs") { surface.openTabs() }
                item("Prev") { surface.prevTab() }
                item("Next") { surface.nextTab() }
                item("Close Tab", ui.rose) { surface.closeTab() }
            }
            item("Paste from phone") {
                // Dialog dismissal can return before Android gives the viewer clipboard access.
                if (surface.hasWindowFocus()) surface.pasteClipboard() else pendingPaste = surface
            }
            segments("Input", listOf("Touch", "Trackpad"), if (surface.trackpadMode) 1 else 0) {
                surface.trackpadMode = it == 1
                preferences.edit().putBoolean("trackpad", surface.trackpadMode).apply()
            }
            val presets = listOf(ScalePreset.SMALL, ScalePreset.NORMAL, ScalePreset.LARGE, ScalePreset.NATIVE)
            segments("Scale", listOf("Small", "Normal", "Large", "1:1"), presets.indexOf(surface.scalePreset)) {
                surface.scalePreset = presets[it]
                preferences.edit().putString("scale", surface.scalePreset.name).apply()
            }
            item("Reset Zoom") { surface.resetZoom() }
            item("Hide Bars") { hideBars(true) }
            item("Disconnect", ui.rose) { finishViewer("Disconnected") }
        }

        private fun updateStatus(value: String) {
            val reconnecting = attempts > 0
            pill.text = if (reconnecting) "Cancel" else "n2t"
            pill.contentDescription = if (reconnecting) "Cancel reconnection" else "n2t controls"
            dot.background = ui.box(if (connected) ui.rose else ui.sand, radius = 4)
            status.text = "$value · ${profile.name}"
            val title = session?.name?.ifBlank { "Unnamed session" } ?: "Managed workspace"
            status.contentDescription = "$title · ${profile.name} · $value"
        }

        fun connect() {
            retryAt = 0
            if (::surface.isInitialized) column.removeView(surface)
            lateinit var source: ViewerSurface
            source = ViewerSurface(this@MainActivity) { text, finished ->
                if (viewer !== this || source !== surface || retryAt != 0L || isDestroyed || isFinishing)
                    return@ViewerSurface
                if (finished) lost(text) else progress(text)
            }
            surface = source
            val scale = preferences.getString("scale", null)
            ScalePreset.entries.find { it.name == scale }?.let { surface.scalePreset = it }
            surface.trackpadMode = preferences.getBoolean("trackpad", false)
            ctrl.isChecked = false
            column.addView(surface, 1, LinearLayout.LayoutParams(MATCH_PARENT, 0, 1f))
            resizeBars()
            surface.requestFocus()
            if (session == null) surface.client.connectDesktop(profile, noBackupFilesDir)
            else surface.client.connect(profile, noBackupFilesDir, session)
        }

        private fun progress(text: String) {
            val active = if (session == null) text == "Connected" || text == "Workspace is empty"
                else text != "Waiting for session…"
            if (!connected && active) {
                connected = true
                attempts = 0
                window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
                lastUsed = profiles.indexOfFirst { it === profile }
            }
            if (attempts == 0) updateStatus(text)
        }

        private fun lost(failure: String) {
            sheet?.dismiss()
            pendingPaste = null
            window.clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
            // Only SshTransport's network error is distinct from authentication and pin failures.
            val reason = if (failure == "Cannot reach the SSH host. Check the address, port and network.")
                "Connection lost" else failure
            val delay = reconnectDelayMillis(attempts, reason, connected || attempts > 0)
                ?: return finishViewer(failure)
            surface.cancelGesture()
            connected = false
            attempts++
            hideBars(false)
            updateStatus("Reconnecting… $attempts/3")
            retryAt = SystemClock.elapsedRealtime() + delay
            scheduleRetry()
        }

        fun scheduleRetry() {
            screen.removeCallbacks(retry)
            if (resumed && retryAt != 0L) screen.postDelayed(retry, retryAt - SystemClock.elapsedRealtime())
        }

        fun stop() {
            screen.removeCallbacks(retry)
            surface.cancelGesture()
            surface.client.stop()
            window.clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        }

        fun finishViewer(message: String) {
            if (viewer !== this) return
            stopViewer()
            keyboard().hideSoftInputFromWindow(screen.windowToken, 0)
            onFinished(message)
        }
    }

    private fun keyboardVisible(): Boolean {
        val insets = screen.rootWindowInsets ?: return false
        return if (Build.VERSION.SDK_INT >= 30) {
            insets.isVisible(WindowInsets.Type.ime())
        } else {
            @Suppress("DEPRECATION")
            insets.systemWindowInsetBottom > insets.stableInsetBottom
        }
    }

    private fun back() {
        when {
            keyboardVisible() -> keyboard().hideSoftInputFromWindow(screen.windowToken, 0)
            viewer != null -> viewer?.finishViewer("Disconnected")
            backToHosts -> showHosts()
            else -> finish()
        }
    }

    @Deprecated("For devices before API 33")
    override fun onBackPressed() = back()

    override fun onConfigurationChanged(newConfig: Configuration) {
        super.onConfigurationChanged(newConfig)
        viewer?.resizeBars()
    }

    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        if (hasFocus) {
            pendingPaste?.pasteClipboard()
            pendingPaste = null
        }
    }

    override fun onResume() {
        super.onResume()
        resumed = true
        viewer?.scheduleRetry()
    }

    override fun onPause() {
        pendingPaste = null
        resumed = false
        viewer?.scheduleRetry()
        super.onPause()
    }

    override fun onDestroy() {
        cancelDiscovery?.invoke()
        stopViewer()
        super.onDestroy()
    }
}
