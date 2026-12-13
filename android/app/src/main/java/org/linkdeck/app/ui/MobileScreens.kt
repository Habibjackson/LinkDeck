package org.linkdeck.app.ui

import android.content.Context
import android.view.Gravity
import android.view.View
import android.view.ViewGroup.LayoutParams.MATCH_PARENT
import android.view.ViewGroup.LayoutParams.WRAP_CONTENT
import android.widget.Button
import android.widget.LinearLayout
import org.linkdeck.app.R
import org.linkdeck.app.connection.ConnectionState

internal fun pageHeading(context: Context, title: String) =
    AppStyle.label(context, title, 32f, AppStyle.text, medium = true).apply {
        isAccessibilityHeading = true
        letterSpacing = -0.025f
        setPadding(0, AppStyle.dp(context, 10), 0, AppStyle.dp(context, 18))
    }

internal class HomeScreen(private val context: Context, openConnection: () -> Unit,
    openTransfers: (receiving: Boolean) -> Unit, chooseFiles: () -> Unit, reconnect: () -> Unit) {
    val content = AppStyle.verticalList(context)
    private val title = AppStyle.label(context, size = 23f, color = AppStyle.onHero, medium = true).apply {
        accessibilityLiveRegion = View.ACCESSIBILITY_LIVE_REGION_POLITE
    }
    private val address = AppStyle.label(context, size = 14f, color = AppStyle.onHeroMuted)
    private val retry = Button(context).apply {
        setText(R.string.home_reconnect)
        tag = AppStyle.PRIMARY_ACTION_TAG
        setOnClickListener { reconnect() }
    }
    private val detail = AppStyle.label(context, size = 14f, color = AppStyle.onHeroMuted)
    private val action = Button(context).apply {
        setText(R.string.home_manage)
        tag = AppStyle.PRIMARY_ACTION_TAG
        setOnClickListener { openConnection() }
    }
    private val quickActions = AppStyle.verticalList(context).apply {
        addView(AppStyle.label(context, context.getString(R.string.home_actions), 18f, AppStyle.text, medium = true).apply {
            isAccessibilityHeading = true
            setPadding(0, AppStyle.dp(context, 12), 0, AppStyle.dp(context, 10))
        })
        addView(destinationRow(context, MobileIcon.FILE, context.getString(R.string.home_files),
            context.getString(R.string.home_files_hint), chooseFiles))
        addView(destinationRow(context, MobileIcon.SEND, context.getString(R.string.home_text),
            context.getString(R.string.home_text_hint)) {
            openTransfers(false)
        })
        addView(destinationRow(context, MobileIcon.RECEIVE, context.getString(R.string.home_receive),
            context.getString(R.string.home_receive_hint)) {
            openTransfers(true)
        })
    }

    init {
        content.addView(pageHeading(context, context.getString(R.string.home_pc)))
        content.addView(AppStyle.card(context).apply {
            background = AppStyle.shape(context, AppStyle.hero, 24)
            val padding = AppStyle.dp(context, 20)
            setPadding(padding, padding, padding, padding)
            addView(LinearLayout(context).apply {
                gravity = Gravity.CENTER_VERTICAL
                addView(iconView(context, MobileIcon.MONITOR, AppStyle.onHeroMuted, 26).apply {
                    background = AppStyle.shape(context, 0xFF49366A.toInt(), 15)
                }, LinearLayout.LayoutParams(AppStyle.dp(context, 50), AppStyle.dp(context, 50)))
                addView(AppStyle.verticalList(context).apply {
                    addView(title)
                    addView(address)
                }, LinearLayout.LayoutParams(0, WRAP_CONTENT, 1f).apply {
                    marginStart = AppStyle.dp(context, 14)
                })
            })
            addView(detail, LinearLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply {
                topMargin = AppStyle.dp(context, 15)
                bottomMargin = AppStyle.dp(context, 9)
            })
            addView(retry, LinearLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT))
            AppStyle.styleTree(retry)
            addView(action, LinearLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT))
            AppStyle.styleTree(action)
            action.setTextColor(AppStyle.hero)
            action.background = AppStyle.ripple(context, AppStyle.onHeroMuted, 12)
        })
        content.addView(quickActions)
    }

    fun update(host: String, state: ConnectionState) {
        val (heading, help) = when (state) {
            ConnectionState.ON_DEMAND -> R.string.home_on_demand to R.string.home_on_demand_help
            ConnectionState.STOPPED -> R.string.home_stopped to R.string.home_stopped_help
            ConnectionState.CONNECTING -> R.string.home_connecting to R.string.home_connecting_help
            ConnectionState.CONNECTED -> R.string.home_connected to R.string.home_connected_help
            ConnectionState.RECONNECTING -> R.string.home_retrying to R.string.home_retrying_help
            ConnectionState.IDENTITY_CHANGED -> R.string.home_changed to R.string.home_changed_help
        }
        address.text = host
        title.setText(heading)
        detail.setText(help)
        retry.visibility = if (state == ConnectionState.RECONNECTING || state == ConnectionState.STOPPED)
            View.VISIBLE else View.GONE
    }
}

internal class TransferScreen(context: Context, private val share: ShareCard, files: DesktopFilesCard,
    onTabChange: () -> Unit) {
    val content = AppStyle.verticalList(context)
    private val sending = share.card
    private val receiving = AppStyle.verticalList(context).apply {
        addView(files.card)
        addView(share.receivedCard)
    }
    private val sendTab = Button(context).apply { text = "Send" }
    private val receiveTab = Button(context).apply { text = "Receive" }
    var isReceiving = false
        private set

    init {
        content.addView(pageHeading(context, "Transfers"))
        content.addView(LinearLayout(context).apply {
            setPadding(AppStyle.dp(context, 4), AppStyle.dp(context, 4),
                AppStyle.dp(context, 4), AppStyle.dp(context, 4))
            background = AppStyle.shape(context, AppStyle.surface, 16, AppStyle.border)
            layoutParams = LinearLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply {
                bottomMargin = AppStyle.dp(context, 16)
            }
            listOf(sendTab, receiveTab).forEachIndexed { index, button ->
                button.isAllCaps = false
                button.stateListAnimator = null
                button.minWidth = 0
                button.minimumWidth = 0
                button.minimumHeight = AppStyle.dp(context, 46)
                button.textSize = 15f
                button.setPadding(0, AppStyle.dp(context, 5), 0, AppStyle.dp(context, 5))
                button.setOnClickListener {
                    val selected = index == 1
                    if (selected != isReceiving) {
                        show(selected)
                        onTabChange()
                    }
                }
                addView(button, LinearLayout.LayoutParams(0, WRAP_CONTENT, 1f))
            }
        })
        content.addView(sending)
        content.addView(receiving)
        show(false)
    }

    fun show(receive: Boolean) {
        if (receive) share.clipboard.stop()
        isReceiving = receive
        sending.visibility = if (receive) View.GONE else View.VISIBLE
        receiving.visibility = if (receive) View.VISIBLE else View.GONE
        listOf(sendTab, receiveTab).forEachIndexed { index, button ->
            val selected = receive == (index == 1)
            button.isSelected = selected
            button.setTextColor(if (selected) AppStyle.accent else AppStyle.muted)
            button.background = AppStyle.ripple(button.context,
                if (selected) AppStyle.accentWash else AppStyle.surface, 12)
        }
    }
}

internal fun settingsScreen(context: Context, open: (MobilePage) -> Unit) =
    AppStyle.verticalList(context).apply {
        addView(pageHeading(context, "Settings"))
        addView(destinationRow(context, MobileIcon.MONITOR, "Connection", "Pairing and background reconnect") {
            open(MobilePage.CONNECTION)
        })
        addView(destinationRow(context, MobileIcon.DATA, "Phone data", "Photos, contacts and recent calls") {
            open(MobilePage.PHONE_DATA)
        })
        addView(destinationRow(context, MobileIcon.BELL, "Notifications", "Choose which apps can forward alerts") {
            open(MobilePage.NOTIFICATIONS)
        })
        addView(destinationRow(context, MobileIcon.PHONE, "Phone controls", "Sound, ringing and wallpaper") {
            open(MobilePage.PHONE_CONTROLS)
        })
    }
