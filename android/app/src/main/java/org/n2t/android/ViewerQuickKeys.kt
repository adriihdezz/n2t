package org.n2t.android

import android.content.Context
import android.view.Gravity
import android.view.View
import android.view.ViewGroup.LayoutParams.MATCH_PARENT
import android.view.ViewGroup.LayoutParams.WRAP_CONTENT
import android.widget.FrameLayout
import android.widget.LinearLayout
import androidx.core.view.ViewCompat

internal data class QuickKeyLayout(val inline: Boolean, val columns: Int, val stackControls: Boolean)

internal fun quickKeyLayout(width: Int, arrows: Boolean, widest: Int, ctrl: Int,
                           target: Int, gap: Int): QuickKeyLayout {
    val controls = maxOf(target, ctrl) + 2 * (target + gap)
    val available = width - controls - gap
    val label = maxOf(target, widest)
    val inline = fitsRow(available, 2, label, gap) && fitsRow(available, 4, target, gap)
    val key = if (arrows) target else label
    val columns = when {
        arrows && fitsRow(width, 4, key, gap) -> 4
        fitsRow(width, 2, key, gap) -> 2
        else -> 1
    }
    return QuickKeyLayout(inline, columns, width < controls)
}

internal class ViewerQuickKeys(
    context: Context,
    private val ui: N2tTheme,
    onCtrl: (Boolean) -> Unit,
    onKey: (Int) -> Unit,
    hideKeyboard: () -> Unit
) : LinearLayout(context) {
    private val ctrl = ui.barToggle("Ctrl") { checked ->
        describeCtrl(checked)
        onCtrl(checked)
    }.apply {
        // Keep the label and its measured width unchanged when toggled.
        textOn = textOff
        minWidth = ui.dp(48)
    }
    private val first = row(
        ui.barButton("Esc", "Escape") { onKey(41) },
        ui.barButton("Tab") { onKey(43) }
    )
    private val leftDown = row(
        ui.barIcon(R.drawable.ic_left, "Left arrow") { onKey(80) },
        ui.barIcon(R.drawable.ic_down, "Down arrow") { onKey(81) }
    )
    private val upRight = row(
        ui.barIcon(R.drawable.ic_up, "Up arrow") { onKey(82) },
        ui.barIcon(R.drawable.ic_right, "Right arrow") { onKey(79) }
    )
    private val arrows = row(leftDown, upRight)
    private val pages = FrameLayout(context).apply {
        // Reserve the taller page so switching keys never resizes the desktop.
        measureAllChildren = true
        for (group in listOf(first, arrows)) {
            addView(group, FrameLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT, Gravity.CENTER_VERTICAL))
        }
    }
    private val page = ui.barIcon(R.drawable.ic_more, "More keys") { showArrows(arrows.visibility != VISIBLE) }
    private val controls = row(ctrl, page, ui.barIcon(R.drawable.ic_keyboard, "Hide keyboard", hideKeyboard))

    init {
        gravity = Gravity.END or Gravity.BOTTOM
        isBaselineAligned = false
        ui.spaceChildren(this)
        addView(pages, MATCH_PARENT, WRAP_CONTENT)
        addView(controls, WRAP_CONTENT, WRAP_CONTENT)
        arrows.visibility = GONE
        describeCtrl(ctrl.isChecked)
    }

    private fun row(vararg keys: View) = LinearLayout(context).apply {
        gravity = Gravity.CENTER_VERTICAL or Gravity.END
        isBaselineAligned = false
        ui.spaceChildren(this)
        for (key in keys) addView(key, WRAP_CONTENT, WRAP_CONTENT)
    }

    private fun showArrows(show: Boolean) {
        first.visibility = if (show) GONE else VISIBLE
        arrows.visibility = if (show) VISIBLE else GONE
        page.setImageResource(if (show) R.drawable.ic_close else R.drawable.ic_more)
        page.contentDescription = if (show) "Back to first page" else "More keys"
        page.tooltipText = page.contentDescription
    }

    private fun describeCtrl(checked: Boolean) {
        ViewCompat.setStateDescription(ctrl, if (checked) "On" else "Off")
    }

    fun releaseCtrl() {
        ctrl.isChecked = false
    }

    fun reset() {
        showArrows(false)
        releaseCtrl()
    }

    private fun View.fillWidth(inline: Boolean) {
        val params = layoutParams as LayoutParams
        params.width = if (inline) 0 else MATCH_PARENT
        params.weight = if (inline) 1f else 0f
    }

    private fun LinearLayout.split(inline: Boolean) {
        orientation = if (inline) HORIZONTAL else VERTICAL
        for (i in 0 until childCount) getChildAt(i).fillWidth(inline)
    }

    override fun onMeasure(widthMeasureSpec: Int, heightMeasureSpec: Int) {
        val width = MeasureSpec.getSize(widthMeasureSpec) - paddingLeft - paddingRight
        ctrl.measure(0, 0)
        val widest = first.widestChild()
        fun layout(arrows: Boolean) = quickKeyLayout(width, arrows, widest,
            ctrl.measuredWidth, ui.dp(48), ui.dp(8))
        val labels = layout(false)
        val arrowColumns = layout(true).columns
        orientation = if (labels.inline) HORIZONTAL else VERTICAL
        controls.orientation = if (labels.stackControls) VERTICAL else HORIZONTAL
        pages.fillWidth(labels.inline)
        first.split(labels.columns == 2)
        arrows.split(arrowColumns == 4)
        leftDown.split(arrowColumns >= 2)
        upRight.split(arrowColumns >= 2)
        super.onMeasure(widthMeasureSpec, heightMeasureSpec)
    }
}
