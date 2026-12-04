package org.linkdeck.app.ui

import android.content.Context
import android.content.res.ColorStateList
import android.graphics.Color
import android.graphics.Typeface
import android.graphics.drawable.GradientDrawable
import android.graphics.drawable.RippleDrawable
import android.graphics.drawable.StateListDrawable
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.widget.Button
import android.widget.CheckBox
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.Switch
import android.widget.TextView
import kotlin.math.roundToInt

internal object AppStyle {
    const val INLINE_ACTION_TAG = "inline_action"
    const val PRIMARY_ACTION_TAG = "primary_action"
    const val DANGER_ACTION_TAG = "danger_action"
    val canvas = Color.rgb(246, 245, 250)
    val surface = Color.WHITE
    val text = Color.rgb(28, 25, 43)
    val muted = Color.rgb(91, 86, 113)
    val border = Color.rgb(226, 222, 239)
    val accent = Color.rgb(82, 55, 185)
    val accentWash = Color.rgb(238, 232, 255)
    val hero = Color.rgb(37, 26, 61)
    val onHero = Color.rgb(250, 247, 255)
    val onHeroMuted = Color.rgb(219, 207, 244)
    private val danger = Color.rgb(160, 39, 74)

    fun dp(context: Context, value: Int): Int =
        (value * context.resources.displayMetrics.density).roundToInt()

    fun shape(context: Context, fill: Int, radius: Int, stroke: Int? = null) =
        GradientDrawable().apply {
            setColor(fill)
            cornerRadius = dp(context, radius).toFloat()
            stroke?.let { setStroke(dp(context, 1), it) }
        }

    fun ripple(context: Context, fill: Int, radius: Int, stroke: Int? = null) =
        RippleDrawable(ColorStateList.valueOf(0x205237B9), shape(context, fill, radius, stroke),
            shape(context, Color.WHITE, radius))

    fun label(context: Context, value: String = "", size: Float = 14f,
        color: Int = muted, medium: Boolean = false) = TextView(context).apply {
        text = value
        textSize = size
        setTextColor(color)
        if (medium) typeface = Typeface.create("sans-serif-medium", Typeface.NORMAL)
        setLineSpacing(dp(context, 3).toFloat(), 1f)
    }

    fun card(context: Context, title: String = ""): LinearLayout = verticalList(context).apply {
        val padding = dp(context, 18)
        setPadding(padding, padding, padding, padding)
        background = shape(context, surface, 22, border)
        layoutParams = LinearLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply {
            bottomMargin = dp(context, 12)
        }
        if (title.isNotEmpty()) addView(label(context, title, 19f, text, medium = true).apply {
            isAccessibilityHeading = true
            setPadding(0, 0, 0, dp(context, 10))
        })
    }

    fun verticalList(context: Context): LinearLayout =
        LinearLayout(context).apply { orientation = LinearLayout.VERTICAL }

    fun disclosure(parent: LinearLayout, label: String, collapseLabel: String, details: View,
        onExpand: () -> Unit = {}): Button {
        details.visibility = View.GONE
        val toggle = Button(parent.context).apply {
            text = label
            setOnClickListener {
                val expanded = details.visibility != View.VISIBLE
                details.visibility = if (expanded) View.VISIBLE else View.GONE
                text = if (expanded) collapseLabel else label
                if (expanded) onExpand()
            }
        }
        parent.addView(toggle, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
            ViewGroup.LayoutParams.WRAP_CONTENT))
        parent.addView(details)
        return toggle
    }

    fun accessRow(label: TextView, action: Button): LinearLayout =
        LinearLayout(label.context).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            addView(label, LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f))
            addView(action, LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply {
                marginStart = dp(context, 8)
            })
        }

    fun styleTree(view: View) {
        when (view) {
            is EditText -> {
                val context = view.context
                view.textSize = 16f
                view.setTextColor(text)
                view.setHintTextColor(muted)
                view.setPadding(dp(context, 14), dp(context, 12), dp(context, 14), dp(context, 12))
                view.background = StateListDrawable().apply {
                    addState(intArrayOf(android.R.attr.state_focused), shape(context, canvas, 12, accent))
                    addState(intArrayOf(), shape(context, canvas, 12, border))
                }
            }
            is Switch -> {
                view.setTextColor(text)
                view.textSize = 16f
                view.minimumHeight = dp(view.context, 48)
            }
            is CheckBox -> {
                view.setTextColor(text)
                view.textSize = 15f
                view.minimumHeight = dp(view.context, 48)
                view.buttonTintList = ColorStateList(
                    arrayOf(intArrayOf(android.R.attr.state_checked), intArrayOf()),
                    intArrayOf(accent, muted),
                )
            }
            is Button -> styleButton(view)
            is TextView -> if (!view.isAccessibilityHeading) {
                view.setTextColor(muted)
                view.setLineSpacing(dp(view.context, 3).toFloat(), 1f)
            }
        }
        if (view is ViewGroup) {
            for (index in 0 until view.childCount) styleTree(view.getChildAt(index))
        }
    }

    private fun styleButton(view: Button) {
        val context = view.context
        val inline = view.tag == INLINE_ACTION_TAG
        val primary = view.tag == PRIMARY_ACTION_TAG
        val destructive = view.tag == DANGER_ACTION_TAG
        view.setAllCaps(false)
        view.textSize = 15f
        view.typeface = Typeface.create("sans-serif-medium", Typeface.NORMAL)
        view.minWidth = 0
        view.minimumWidth = 0
        view.minHeight = dp(context, 48)
        view.minimumHeight = dp(context, 48)
        view.setPadding(dp(context, 14), dp(context, 8), dp(context, 14), dp(context, 8))
        view.stateListAnimator = null
        view.setTextColor(ColorStateList(
            arrayOf(intArrayOf(-android.R.attr.state_enabled), intArrayOf()),
            intArrayOf(muted, when {
                primary -> Color.WHITE
                destructive -> danger
                else -> accent
            }),
        ))
        view.background = StateListDrawable().apply {
            addState(intArrayOf(-android.R.attr.state_enabled), shape(context, canvas, 12))
            addState(intArrayOf(), ripple(context,
                if (primary) accent else if (inline || destructive) surface else accentWash,
                12, if (inline || destructive) border else null))
        }
        (view.layoutParams as? LinearLayout.LayoutParams)?.let { params ->
            params.topMargin = if (inline) 0 else dp(context, 8)
            view.layoutParams = params
        }
    }
}
