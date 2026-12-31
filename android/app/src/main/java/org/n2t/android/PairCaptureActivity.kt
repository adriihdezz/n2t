package org.n2t.android

import android.content.pm.PackageManager
import android.graphics.Color
import android.os.Bundle
import android.view.Gravity
import android.view.View
import android.view.ViewGroup.LayoutParams.MATCH_PARENT
import android.view.ViewGroup.LayoutParams.WRAP_CONTENT
import android.view.WindowManager
import android.widget.LinearLayout
import android.widget.ToggleButton
import androidx.core.graphics.ColorUtils
import androidx.core.view.ViewCompat
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import com.google.zxing.client.android.R as ZxingR
import com.journeyapps.barcodescanner.CaptureActivity
import com.journeyapps.barcodescanner.DecoratedBarcodeView

class PairCaptureActivity : CaptureActivity() {
    override fun onCreate(state: Bundle?) {
        window.addFlags(WindowManager.LayoutParams.FLAG_SECURE)
        super.onCreate(state)
    }

    override fun initializeContent(): DecoratedBarcodeView {
        WindowCompat.setDecorFitsSystemWindows(window, false)
        val ui = N2tTheme(this)
        val screen = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setBackgroundColor(ui.bg)
            ViewCompat.setOnApplyWindowInsetsListener(this) { view, insets ->
                val safe = insets.getInsets(WindowInsetsCompat.Type.systemBars() or
                    WindowInsetsCompat.Type.displayCutout())
                view.setPadding(safe.left, safe.top, safe.right, safe.bottom)
                insets
            }
        }
        val header = LinearLayout(this).apply {
            gravity = Gravity.CENTER_VERTICAL
            setPadding(ui.dp(12), ui.dp(8), ui.dp(12), ui.dp(8))
            ui.spaceChildren(this)
        }
        screen.addView(header, MATCH_PARENT, WRAP_CONTENT)
        layoutInflater.inflate(ZxingR.layout.zxing_capture, screen)
        val scanner = screen.findViewById<DecoratedBarcodeView>(ZxingR.id.zxing_barcode_scanner)
        scanner.statusView.visibility = View.GONE
        scanner.viewFinder.setLaserVisibility(false)
        scanner.viewFinder.setMaskColor(ColorUtils.setAlphaComponent(ui.bg, 160))
        val frame = ui.box(Color.TRANSPARENT, ui.rose).apply { setStroke(ui.dp(2), ui.rose) }
        scanner.viewFinder.overlay.add(frame)
        scanner.barcodeView.addOnLayoutChangeListener { _, _, _, _, _, _, _, _, _ ->
            scanner.barcodeView.framingRect?.let { frame.bounds = it }
        }

        header.addView(ui.barIcon(R.drawable.ic_close, "Close") { finish() }.apply {
            isFocusable = true
        })
        header.addView(ui.label("Scan pairing QR", 17f, ui.strong, bold = true).apply {
            gravity = Gravity.CENTER
            isAccessibilityHeading = true
        }, LinearLayout.LayoutParams(0, WRAP_CONTENT, 1f))
        if (packageManager.hasSystemFeature(PackageManager.FEATURE_CAMERA_FLASH)) {
            val torch = ToggleButton(this).apply {
                id = android.R.id.toggle
                textOn = ""
                textOff = ""
                ui.button("", compact = true, button = this)
                foreground = getDrawable(R.drawable.ic_torch)
                foregroundGravity = Gravity.CENTER
                foregroundTintList = textColors
                contentDescription = "Torch"
                tooltipText = contentDescription
                ViewCompat.setStateDescription(this, "Off")
                setOnCheckedChangeListener { button, checked ->
                    ViewCompat.setStateDescription(button, if (checked) "On" else "Off")
                }
                onTap { if (isChecked) scanner.setTorchOn() else scanner.setTorchOff() }
            }
            header.addView(torch, ui.dp(48), ui.dp(48))
            scanner.setTorchListener(object : DecoratedBarcodeView.TorchListener {
                override fun onTorchOn() { torch.isChecked = true }
                override fun onTorchOff() { torch.isChecked = false }
            })
        }
        setContentView(screen)
        return scanner
    }
}
