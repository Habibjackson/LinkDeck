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
import androidx.core.graphics.PathParser
import androidx.core.graphics.withTranslation
import org.linkdeck.app.R

internal enum class MobilePage(val title: String, val tab: Int, val isDetail: Boolean = false) {
    HOME("LinkDeck", 0), TRANSFERS("Transfers", 1), SETTINGS("Settings", 2),
    PAIRING("Pair a PC", 0, true), CONNECTION("Connection", 2, true), PHONE_DATA("Phone data", 2, true),
    NOTIFICATIONS("Notifications", 2, true), PHONE_CONTROLS("Phone controls", 2, true),
}

internal class MobileLayout(activity: Activity, navigate: (MobilePage) -> Unit, goBack: () -> Unit) {
    private val context = activity
    val root = AppStyle.verticalList(context).apply { setBackgroundColor(AppStyle.canvas) }
    private val headerTitle = AppStyle.label(context, size = 22f, color = AppStyle.text, medium = true)
    private val brandIcon = ImageView(context).apply {
        setImageResource(R.mipmap.ic_linkdeck)
        importantForAccessibility = View.IMPORTANT_FOR_ACCESSIBILITY_NO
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

/** Rounded 24-unit paths matching the desktop navigation and action icons. */
internal enum class MobileIcon(data: String) {
    HOME("M3 10.5Q3 9.4 4 8.6L10.5 3.5Q12 2.3 13.5 3.5L20 8.6Q21 9.4 21 10.5V19Q21 21 19 21H5Q3 21 3 19Z M9.5 17H14.5"),
    TRANSFERS("M3 8H20L15 3 M21 16H4L9 21"),
    SETTINGS("M3 7H6 M12 7H21 M3 17H12 M18 17H21 M12 7A3 3 0 1 1 6 7A3 3 0 1 1 12 7Z M18 17A3 3 0 1 1 12 17A3 3 0 1 1 18 17Z"),
    MONITOR("M5 3.5H19Q21.5 3.5 21.5 6V14Q21.5 16.5 19 16.5H5Q2.5 16.5 2.5 14V6Q2.5 3.5 5 3.5Z M12 17V20.5 M7.5 20.5H16.5"),
    FILE("M5 5Q5 2.5 7.5 2.5H14L19 7.5V19Q19 21.5 16.5 21.5H7.5Q5 21.5 5 19Z M14 3V8H19 M9 12H15 M9 16H13"),
    SEND("M3 10L20 3Q21.5 2.5 21 4L14 21L10.5 13.5Z M10.5 13.5L16 8"),
    RECEIVE("M12 3V15 M7.5 10.5L12 15L16.5 10.5 M3.5 15V18Q3.5 21 6.5 21H17.5Q20.5 21 20.5 18V15"),
    DATA("M7 3H17Q21 3 21 7V17Q21 21 17 21H7Q3 21 3 17V7Q3 3 7 3Z M3.5 17L8 12.5Q9 11.5 10 12.5L16.5 19 M13.5 16L16 13.5Q17 12.5 18 13.5L21 16.5 M16.5 8.5A1.5 1.5 0 1 1 13.5 8.5A1.5 1.5 0 1 1 16.5 8.5Z"),
    BELL("M4 17Q6 14 6 10C6 1 18 1 18 10Q18 14 20 17Z M10 20Q12 22 14 20"),
    PHONE("M8.5 2.5H15.5Q18.5 2.5 18.5 5.5V18.5Q18.5 21.5 15.5 21.5H8.5Q5.5 21.5 5.5 18.5V5.5Q5.5 2.5 8.5 2.5Z M10.5 18H13.5"),
    BACK("M14.5 5.5L8 12L14.5 18.5"),
    FORWARD("M9.5 5.5L16 12L9.5 18.5");

    private val outline: Path = PathParser.createPathFromPathData(data)

    fun drawable(context: Context, color: Int, size: Int = 22): Drawable {
        val pixels = AppStyle.dp(context, size)
        return object : Drawable() {
            private val paint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
                this.color = color
                style = Paint.Style.STROKE
                strokeWidth = 1.85f
                strokeCap = Paint.Cap.ROUND
                strokeJoin = Paint.Join.ROUND
            }

            override fun draw(canvas: Canvas) {
                canvas.withTranslation(bounds.left.toFloat(), bounds.top.toFloat()) {
                    scale(bounds.width() / 24f, bounds.height() / 24f)
                    drawPath(outline, paint)
                }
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
