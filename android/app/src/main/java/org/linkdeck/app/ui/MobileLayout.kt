package org.linkdeck.app.ui

import android.app.Activity
import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.ColorFilter
import android.graphics.Paint
import android.graphics.Path
import android.graphics.PixelFormat
import android.graphics.drawable.Drawable
import android.os.Build
import android.view.Gravity
import android.view.View
import android.view.ViewGroup.LayoutParams.MATCH_PARENT
import android.view.ViewGroup.LayoutParams.WRAP_CONTENT
import android.view.WindowInsets
import android.view.accessibility.AccessibilityNodeInfo
import android.widget.Button
import android.widget.FrameLayout
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import android.annotation.TargetApi

internal enum class MobilePage(val title: String, val tab: Int, val isDetail: Boolean = false) {
    HOME("LinkDeck", 0), TRANSFERS("Transfers", 1), SETTINGS("Settings", 2),
    PAIRING("Pair a PC", 0, true), CONNECTION("Connection", 2, true), PHONE_DATA("Phone data", 2, true),
    NOTIFICATIONS("Notifications", 2, true), PHONE_CONTROLS("Phone controls", 2, true),
}

internal class MobileLayout(activity: Activity, navigate: (MobilePage) -> Unit, goBack: () -> Unit) {
    private val context = activity
    val root = AppStyle.verticalList(context).apply { setBackgroundColor(AppStyle.canvas) }
    private val headerTitle = AppStyle.label(context, size = 22f, color = AppStyle.text, medium = true)
    private val brandIcon = iconView(context, MobileIcon.LINK, AppStyle.accent, 22).apply {
        background = AppStyle.shape(context, AppStyle.accentWash, 13)
        setPadding(dp(9), dp(9), dp(9), dp(9))
    }
    private val back = Button(context).apply {
        contentDescription = "Go back"
        minWidth = 0
        minimumWidth = 0
        minimumHeight = 0
        setPadding(0, 0, 0, 0)
        setCompoundDrawables(null, MobileIcon.BACK.drawable(context, AppStyle.text), null, null)
        gravity = Gravity.CENTER
        background = AppStyle.ripple(context, Color.TRANSPARENT, 12)
        stateListAnimator = null
        setOnClickListener { goBack() }
    }
    private val pages = FrameLayout(context)
    private val scrolls = mutableMapOf<MobilePage, ScrollView>()
    private val feedback = AppStyle.label(context, size = 14f, color = AppStyle.text).apply {
        visibility = View.GONE
        accessibilityLiveRegion = View.ACCESSIBILITY_LIVE_REGION_POLITE
        background = AppStyle.shape(context, AppStyle.accentWash, 14)
        setPadding(dp(14), dp(8), dp(14), dp(8))
    }
    private val navigation = LinearLayout(context).apply {
        gravity = Gravity.CENTER_VERTICAL
        setPadding(dp(16), dp(5), dp(16), dp(5))
        setBackgroundColor(AppStyle.surface)
    }
    private val navigationDivider = View(context).apply { setBackgroundColor(AppStyle.border) }
    private var keyboardVisible = false
    private var pairingOnly = false
    private val tabs = listOf(
        Triple(MobilePage.HOME, "Home", MobileIcon.HOME),
        Triple(MobilePage.TRANSFERS, "Transfers", MobileIcon.TRANSFERS),
        Triple(MobilePage.SETTINGS, "Settings", MobileIcon.SETTINGS),
    ).map { (page, label, icon) ->
        Button(context).apply {
            text = label
            textSize = 12f
            isAllCaps = false
            stateListAnimator = null
            minWidth = 0
            minimumWidth = 0
            minimumHeight = dp(52)
            setPadding(dp(3), dp(5), dp(3), dp(5))
            gravity = Gravity.CENTER
            compoundDrawablePadding = dp(2)
            setOnClickListener { navigate(page) }
            navigation.addView(this, LinearLayout.LayoutParams(0, WRAP_CONTENT, 1f).apply {
                marginStart = dp(3)
                marginEnd = dp(3)
            })
        } to icon
    }

    init {
        root.addView(LinearLayout(context).apply {
            gravity = Gravity.CENTER_VERTICAL
            minimumHeight = dp(60)
            setPadding(dp(20), dp(5), dp(20), dp(5))
            addView(brandIcon, LinearLayout.LayoutParams(dp(40), dp(40)))
            addView(back, LinearLayout.LayoutParams(dp(48), dp(48)))
            addView(headerTitle, LinearLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply {
                marginStart = dp(10)
            })
        })
        root.addView(pages, LinearLayout.LayoutParams(MATCH_PARENT, 0, 1f))
        root.addView(feedback, LinearLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply {
            setMargins(dp(20), dp(4), dp(20), dp(8))
        })
        root.addView(navigationDivider, LinearLayout.LayoutParams(MATCH_PARENT, dp(1)))
        root.addView(navigation)
        if (Build.VERSION.SDK_INT >= 30) installInsets(activity)
    }

    fun register(page: MobilePage, content: LinearLayout) {
        val scroll = ScrollView(context).apply {
            isFillViewport = true
            isVerticalScrollBarEnabled = false
            accessibilityPaneTitle = if (page == MobilePage.HOME) "Home" else page.title
            visibility = View.GONE
            setPadding(dp(20), dp(9), dp(20), dp(16))
            addView(content, FrameLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT))
        }
        scrolls[page] = scroll
        pages.addView(scroll, FrameLayout.LayoutParams(MATCH_PARENT, MATCH_PARENT))
    }

    fun show(page: MobilePage, activeTab: Int, pairingOnly: Boolean) {
        this.pairingOnly = pairingOnly
        for ((key, scroll) in scrolls) scroll.visibility = if (key == page) View.VISIBLE else View.GONE
        feedback.visibility = View.GONE
        val detail = page.isDetail && !pairingOnly
        brandIcon.visibility = if (detail) View.GONE else View.VISIBLE
        back.visibility = if (detail) View.VISIBLE else View.GONE
        headerTitle.text = if (detail) page.title else "LinkDeck"
        headerTitle.isAccessibilityHeading = detail
        updateNavigationVisibility()
        tabs.forEachIndexed { index, (button, icon) ->
            val selected = index == activeTab
            val color = if (selected) AppStyle.accent else AppStyle.muted
            button.isSelected = selected
            button.setTextColor(color)
            button.background = AppStyle.ripple(context,
                if (selected) AppStyle.accentWash else Color.TRANSPARENT, 15)
            button.setCompoundDrawables(null, icon.drawable(context, color), null, null)
        }
    }

    fun showStatus(message: String) {
        feedback.text = message
        feedback.visibility = if (message.isBlank()) View.GONE else View.VISIBLE
    }

    fun scrollToTop(page: MobilePage) {
        scrolls.getValue(page).scrollTo(0, 0)
    }

    private fun updateNavigationVisibility() {
        navigation.visibility = if (pairingOnly || keyboardVisible) View.GONE else View.VISIBLE
        navigationDivider.visibility = navigation.visibility
    }

    @TargetApi(30)
    private fun installInsets(activity: Activity) {
        activity.window.setDecorFitsSystemWindows(false)
        root.setOnApplyWindowInsetsListener { view, insets ->
            val bars = insets.getInsets(WindowInsets.Type.systemBars() or WindowInsets.Type.displayCutout())
            val ime = insets.getInsets(WindowInsets.Type.ime())
            view.setPadding(bars.left, bars.top, bars.right, maxOf(bars.bottom, ime.bottom))
            keyboardVisible = insets.isVisible(WindowInsets.Type.ime())
            updateNavigationVisibility()
            insets
        }
    }

    private fun dp(value: Int): Int = AppStyle.dp(context, value)
}

internal fun iconView(context: Context, icon: MobileIcon, color: Int, size: Int) = ImageView(context).apply {
    setImageDrawable(icon.drawable(context, color, size))
    scaleType = ImageView.ScaleType.CENTER
    importantForAccessibility = View.IMPORTANT_FOR_ACCESSIBILITY_NO
}

internal fun destinationRow(context: Context, icon: MobileIcon, title: String, detail: String,
    action: () -> Unit): LinearLayout = LinearLayout(context).apply {
    val padding = AppStyle.dp(context, 14)
    gravity = Gravity.CENTER_VERTICAL
    minimumHeight = AppStyle.dp(context, 72)
    setPadding(padding, AppStyle.dp(context, 12), padding, AppStyle.dp(context, 12))
    background = AppStyle.ripple(context, AppStyle.surface, 18, AppStyle.border)
    isFocusable = true
    setOnClickListener { action() }
    contentDescription = "$title. $detail"
    accessibilityDelegate = object : View.AccessibilityDelegate() {
        override fun onInitializeAccessibilityNodeInfo(host: View, info: AccessibilityNodeInfo) {
            super.onInitializeAccessibilityNodeInfo(host, info)
            info.className = Button::class.java.name
        }
    }
    layoutParams = LinearLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply {
        bottomMargin = AppStyle.dp(context, 9)
    }
    addView(iconView(context, icon, AppStyle.accent, 23).apply {
        background = AppStyle.shape(context, AppStyle.accentWash, 12)
    }, LinearLayout.LayoutParams(AppStyle.dp(context, 43), AppStyle.dp(context, 43)))
    addView(AppStyle.verticalList(context).apply {
        importantForAccessibility = View.IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS
        addView(AppStyle.label(context, title, 16f, AppStyle.text, medium = true))
        addView(AppStyle.label(context, detail, 13f))
    }, LinearLayout.LayoutParams(0, WRAP_CONTENT, 1f).apply {
        marginStart = AppStyle.dp(context, 12)
        marginEnd = AppStyle.dp(context, 8)
    })
    addView(iconView(context, MobileIcon.FORWARD, AppStyle.muted, 19))
}

internal enum class MobileIcon {
    LINK, HOME, TRANSFERS, SETTINGS, MONITOR, FILE, SEND, RECEIVE, DATA, BELL, PHONE, BACK, FORWARD;

    fun drawable(context: Context, color: Int, size: Int = 22): Drawable {
        val pixels = AppStyle.dp(context, size)
        return object : Drawable() {
            private val paint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
                this.color = color
                style = Paint.Style.STROKE
                strokeWidth = 1.65f
                strokeCap = Paint.Cap.ROUND
                strokeJoin = Paint.Join.ROUND
            }
            private val path = Path()

            override fun draw(canvas: Canvas) {
                fun line(vararg coordinates: Int) {
                    path.reset()
                    path.moveTo(coordinates[0].toFloat(), coordinates[1].toFloat())
                    for (index in 2 until coordinates.size step 2)
                        path.lineTo(coordinates[index].toFloat(), coordinates[index + 1].toFloat())
                    canvas.drawPath(path, paint)
                }
                canvas.save()
                canvas.translate(bounds.left.toFloat(), bounds.top.toFloat())
                canvas.scale(bounds.width() / 24f, bounds.height() / 24f)
                when (this@MobileIcon) {
                    LINK -> {
                        canvas.drawArc(2f, 7f, 13f, 17f, 55f, 250f, false, paint)
                        canvas.drawArc(11f, 7f, 22f, 17f, 235f, 250f, false, paint)
                        line(8, 12, 16, 12)
                    }
                    HOME -> {
                        line(3, 10, 12, 3, 21, 10, 20, 10, 20, 21, 4, 21, 4, 10)
                        line(10, 21, 10, 15, 14, 15, 14, 21)
                    }
                    TRANSFERS -> {
                        line(4, 8, 20, 8, 16, 4)
                        line(20, 16, 4, 16, 8, 20)
                    }
                    SETTINGS -> {
                        line(4, 5, 20, 5)
                        line(4, 12, 20, 12)
                        line(4, 19, 20, 19)
                        line(8, 3, 8, 7)
                        line(16, 10, 16, 14)
                        line(10, 17, 10, 21)
                    }
                    MONITOR -> {
                        canvas.drawRoundRect(2f, 3f, 22f, 17f, 2f, 2f, paint)
                        line(12, 17, 12, 21)
                        line(8, 21, 16, 21)
                    }
                    FILE -> {
                        line(5, 2, 14, 2, 19, 7, 19, 22, 5, 22, 5, 2)
                        line(14, 2, 14, 7, 19, 7)
                        line(9, 12, 15, 12)
                        line(9, 16, 13, 16)
                    }
                    SEND -> {
                        line(3, 11, 21, 3, 13, 21, 11, 13, 3, 11)
                        line(11, 13, 17, 7)
                    }
                    RECEIVE -> {
                        line(12, 3, 12, 15)
                        line(8, 11, 12, 15, 16, 11)
                        line(4, 15, 4, 21, 20, 21, 20, 15)
                    }
                    DATA -> {
                        canvas.drawRoundRect(3f, 4f, 21f, 20f, 2f, 2f, paint)
                        canvas.drawCircle(9f, 9f, 1.4f, paint)
                        line(5, 17, 10, 13, 13, 15, 17, 11, 20, 15)
                    }
                    BELL -> {
                        path.reset()
                        path.moveTo(4f, 18f)
                        path.lineTo(6f, 15f)
                        path.lineTo(6f, 10f)
                        path.cubicTo(6f, 2f, 18f, 2f, 18f, 10f)
                        path.lineTo(18f, 15f)
                        path.lineTo(20f, 18f)
                        path.close()
                        canvas.drawPath(path, paint)
                        line(10, 21, 14, 21)
                    }
                    PHONE -> {
                        canvas.drawRoundRect(6f, 2f, 18f, 22f, 3f, 3f, paint)
                        line(10, 18, 14, 18)
                    }
                    BACK -> line(14, 6, 8, 12, 14, 18)
                    FORWARD -> line(9, 6, 15, 12, 9, 18)
                }
                canvas.restore()
            }

            override fun getIntrinsicWidth() = pixels
            override fun getIntrinsicHeight() = pixels
            override fun setAlpha(alpha: Int) { paint.alpha = alpha }
            override fun setColorFilter(colorFilter: ColorFilter?) { paint.colorFilter = colorFilter }
            @Deprecated("Required by Drawable")
            override fun getOpacity() = PixelFormat.TRANSLUCENT
        }.apply { setBounds(0, 0, pixels, pixels) }
    }
}
