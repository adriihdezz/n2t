package org.n2t.android

import android.app.Dialog
import android.content.Context
import android.content.res.ColorStateList
import android.graphics.Color
import android.graphics.Typeface
import android.graphics.drawable.ColorDrawable
import android.graphics.drawable.GradientDrawable
import android.graphics.drawable.InsetDrawable
import android.graphics.drawable.LayerDrawable
import android.graphics.drawable.ShapeDrawable
import android.graphics.drawable.StateListDrawable
import android.graphics.drawable.shapes.PathShape
import android.text.TextUtils
import android.view.Gravity
import android.view.HapticFeedbackConstants
import android.view.View
import android.view.ViewGroup.LayoutParams.MATCH_PARENT
import android.view.ViewGroup.LayoutParams.WRAP_CONTENT
import android.view.WindowManager
import android.widget.Button
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.RadioButton
import android.widget.RadioGroup
import android.widget.ScrollView
import android.widget.TextView
import android.widget.ToggleButton
import androidx.core.graphics.PathParser
import kotlin.math.roundToInt

internal fun View.onTap(action: () -> Unit) {
    setOnClickListener {
        performHapticFeedback(HapticFeedbackConstants.KEYBOARD_TAP)
        action()
    }
}

internal class N2tTheme(private val context: Context) {
    val bg = context.getColor(R.color.n2t_bg)
    val canvas = context.getColor(R.color.n2t_canvas)
    val surface = context.getColor(R.color.n2t_surface)
    val border = context.getColor(R.color.n2t_border)
    val borderStrong = context.getColor(R.color.n2t_border_strong)
    val strong = context.getColor(R.color.n2t_strong)
    val text = context.getColor(R.color.n2t_text)
    val muted = context.getColor(R.color.n2t_muted)
    val sand = context.getColor(R.color.n2t_sand)
    val rose = context.getColor(R.color.n2t_rose)

    fun dp(value: Int) = (value * context.resources.displayMetrics.density).roundToInt()

    fun box(fill: Int = surface, line: Int = border, radius: Int = 16) = GradientDrawable().apply {
        setColor(fill)
        setStroke(dp(1), line)
        cornerRadius = dp(radius).toFloat()
    }

    private val checked = intArrayOf(android.R.attr.state_checked)
    private val disabled = intArrayOf(-android.R.attr.state_enabled)
    private val normal = intArrayOf()

    fun interactive(fill: Int = surface, line: Int = border, radius: Int = 16) = StateListDrawable().apply {
        addState(checked, box(rose, rose, radius))
        addState(intArrayOf(android.R.attr.state_pressed), box(if (fill == rose) sand else canvas, rose, radius))
        addState(intArrayOf(android.R.attr.state_focused), box(fill, if (fill == rose) strong else rose, radius))
        addState(intArrayOf(android.R.attr.state_selected), box(fill, rose, radius))
        addState(disabled, box(canvas, border, radius))
        addState(normal, box(fill, line, radius))
    }

    fun label(value: String, size: Float = 15f, color: Int = text, bold: Boolean = false) =
        TextView(context).apply {
            text = value
            textSize = size
            setTextColor(color)
            if (bold) typeface = Typeface.DEFAULT_BOLD
        }

    fun button(value: String, primary: Boolean = false, compact: Boolean = false,
               color: Int = if (primary) bg else strong, button: Button = Button(context)): Button {
        val inset = if (compact) dp(6) else 0
        val face = if (primary) interactive(rose, rose, 24)
            else interactive(surface, borderStrong, if (compact) 24 else 12)
        return button.apply {
            text = value
            isAllCaps = false
            textSize = if (compact) 13f else 15f
            setSingleLine()
            ellipsize = TextUtils.TruncateAt.END
            gravity = Gravity.CENTER
            stateListAnimator = null
            backgroundTintList = null
            background = InsetDrawable(face, 0, inset, 0, inset)
            setTextColor(ColorStateList(arrayOf(disabled, checked, normal), intArrayOf(muted, bg, color)))
            minWidth = dp(48)
            minimumWidth = dp(48)
            minHeight = dp(48)
            minimumHeight = dp(48)
            val pad = dp(if (compact) 10 else 16)
            setPadding(pad, inset, pad, inset)
        }
    }

    fun barButton(value: String, description: String = value, click: () -> Unit) =
        button(value, compact = true).apply {
            contentDescription = description
            isFocusable = false
            if (value.length == 1) {
                textSize = 21f
                setPadding(dp(6), 0, dp(6), 0)
            }
            onTap(click)
        }

    fun barToggle(value: String, change: (Boolean) -> Unit) = ToggleButton(context).apply {
        textOn = value
        textOff = value
        isSaveEnabled = false
        isFocusable = false
        button(value, compact = true, button = this)
        setOnCheckedChangeListener { _, checked -> change(checked) }
        onTap {}
    }

    fun fab(value: String, click: () -> Unit) = button(value, primary = true).apply {
        elevation = dp(6).toFloat()
        val pad = dp(24)
        setPadding(pad, 0, pad, 0)
        onTap(click)
    }

    inner class Sheet(title: String) : Dialog(context, android.R.style.Theme_Material_Dialog_NoActionBar) {
        private val rows = LinearLayout(context).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(0, dp(10), 0, dp(16))
        }

        init {
            setCanceledOnTouchOutside(true)
            setContentView(ScrollView(context).apply {
                val r = dp(24).toFloat()
                fun top(color: Int) = GradientDrawable().apply {
                    setColor(color)
                    cornerRadii = floatArrayOf(r, r, r, r, 0f, 0f, 0f, 0f)
                }
                background = LayerDrawable(arrayOf(top(borderStrong), top(surface))).apply {
                    setLayerInsetTop(1, 1)
                }
                addView(rows, MATCH_PARENT, WRAP_CONTENT)
            })
            window!!.apply {
                addFlags(WindowManager.LayoutParams.FLAG_SECURE)
                setBackgroundDrawable(ColorDrawable(Color.TRANSPARENT))
                setGravity(Gravity.BOTTOM)
                setLayout(MATCH_PARENT, WRAP_CONTENT)
            }
            rows.addView(View(context).apply {
                background = box(borderStrong, Color.TRANSPARENT, 2)
            }, LinearLayout.LayoutParams(dp(36), dp(4)).apply { gravity = Gravity.CENTER_HORIZONTAL })
            rows.addView(label(title, 18f, strong, bold = true).apply {
                isAccessibilityHeading = true
                setSingleLine()
                ellipsize = TextUtils.TruncateAt.END
                setPadding(dp(20), dp(16), dp(20), dp(10))
            })
        }

        fun item(title: String, color: Int = text, click: () -> Unit) {
            rows.addView(button(title, color = color).apply {
                gravity = Gravity.START or Gravity.CENTER_VERTICAL
                background = interactive(Color.TRANSPARENT, Color.TRANSPARENT, 0)
                setPadding(dp(20), 0, dp(20), 0)
                onTap {
                    if (isShowing) {
                        dismiss()
                        click()
                    }
                }
            }, MATCH_PARENT, WRAP_CONTENT)
        }

        fun segments(title: String, options: List<String>, selected: Int, change: (Int) -> Unit) {
            rows.addView(label(title, 13f, muted, bold = true).apply {
                setPadding(dp(20), dp(10), dp(20), 0)
            })
            val group = RadioGroup(context).apply {
                orientation = LinearLayout.HORIZONTAL
                setPadding(dp(14), 0, dp(14), 0)
            }
            options.forEachIndexed { index, value ->
                val choice = RadioButton(context).apply {
                    id = View.generateViewId()
                    buttonDrawable = null
                    isChecked = index == selected
                }
                button(value, compact = true, button = choice).apply {
                    setPadding(0, 0, 0, 0)
                    contentDescription = "$title · $value"
                    onTap { if (isShowing) change(index) }
                }
                group.addView(choice, RadioGroup.LayoutParams(0, WRAP_CONTENT, 1f).apply {
                    marginStart = dp(2)
                    marginEnd = dp(2)
                })
            }
            rows.addView(group)
        }
    }

    fun wordmark(): ImageView {
        // Bevel Cut paths from site/assets/logo.svg.
        fun shape(data: String, color: Int) =
            ShapeDrawable(PathShape(requireNotNull(PathParser.createPathFromPathData(data)), 240f, 88f)).apply {
                paint.color = color
                intrinsicWidth = 240
                intrinsicHeight = 88
            }
        val letters = shape("M12 76V22L22 12H62L72 22V76H54V28H30V76H12Z" +
            "M174 12H192V24H218V38H192V60H218V76H184L174 66V38H164V24H174V12Z", sand)
        val two = shape("M86 22L96 12H144L154 22V42L144 52H104V60H154V76H86V46L96 36H136V28H86V22Z", rose)
        return ImageView(context).apply {
            setImageDrawable(LayerDrawable(arrayOf(letters, two)))
            scaleType = ImageView.ScaleType.FIT_START
            contentDescription = "n2t"
        }
    }
}
