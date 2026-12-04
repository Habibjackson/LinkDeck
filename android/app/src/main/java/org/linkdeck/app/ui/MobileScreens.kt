package org.linkdeck.app.ui

import android.content.Context
import android.view.Gravity
import android.view.View
import android.view.ViewGroup.LayoutParams.MATCH_PARENT
import android.view.ViewGroup.LayoutParams.WRAP_CONTENT
import android.widget.Button
import android.widget.LinearLayout

internal fun pageHeading(context: Context, title: String) =
    AppStyle.label(context, title, 32f, AppStyle.text, medium = true).apply {
        isAccessibilityHeading = true
        letterSpacing = -0.025f
        setPadding(0, AppStyle.dp(context, 10), 0, AppStyle.dp(context, 18))
    }

internal class HomeScreen(context: Context, openPairing: () -> Unit, openConnection: () -> Unit,
    openTransfers: (receiving: Boolean) -> Unit) {
    val content = AppStyle.verticalList(context)
    private val title = AppStyle.label(context, size = 23f, color = AppStyle.onHero, medium = true)
    private val detail = AppStyle.label(context, size = 14f, color = AppStyle.onHeroMuted)
    private var paired = false
    private val action = Button(context).apply {
        tag = AppStyle.PRIMARY_ACTION_TAG
        setOnClickListener { if (paired) openConnection() else openPairing() }
    }
    private val quickActions = AppStyle.verticalList(context).apply {
        addView(AppStyle.label(context, "Quick actions", 18f, AppStyle.text, medium = true).apply {
            isAccessibilityHeading = true
            setPadding(0, AppStyle.dp(context, 12), 0, AppStyle.dp(context, 10))
        })
        addView(destinationRow(context, MobileIcon.SEND, "Send to PC", "Send text or a link") {
            openTransfers(false)
        })
        addView(destinationRow(context, MobileIcon.RECEIVE, "Receive from PC", "Check for files and links") {
            openTransfers(true)
        })
    }

    init {
        content.addView(pageHeading(context, "Your PC"))
        content.addView(AppStyle.card(context).apply {
            background = AppStyle.shape(context, AppStyle.hero, 24)
            val padding = AppStyle.dp(context, 20)
            setPadding(padding, padding, padding, padding)
            addView(LinearLayout(context).apply {
                gravity = Gravity.CENTER_VERTICAL
                addView(iconView(context, MobileIcon.MONITOR, AppStyle.onHeroMuted, 26).apply {
                    background = AppStyle.shape(context, 0xFF49366A.toInt(), 15)
                }, LinearLayout.LayoutParams(AppStyle.dp(context, 50), AppStyle.dp(context, 50)))
                addView(title, LinearLayout.LayoutParams(0, WRAP_CONTENT, 1f).apply {
                    marginStart = AppStyle.dp(context, 14)
                })
            })
            addView(detail, LinearLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply {
                topMargin = AppStyle.dp(context, 15)
                bottomMargin = AppStyle.dp(context, 9)
            })
            addView(action, LinearLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT))
            AppStyle.styleTree(action)
            action.setTextColor(AppStyle.hero)
            action.background = AppStyle.ripple(context, AppStyle.onHeroMuted, 12)
        })
        content.addView(quickActions)
    }

    fun update(isPaired: Boolean, keepConnected: Boolean) {
        paired = isPaired
        title.text = if (paired) "PC paired" else "Ready to pair"
        detail.text = when {
            !paired -> "Create a pairing invitation in LinkDeck on your PC to get started."
            keepConnected -> "Keep connected is on. LinkDeck reconnects in the background."
            else -> "Keep connected is off. You can still send and receive on demand."
        }
        action.text = if (paired) "Manage connection" else "Pair a PC"
        quickActions.visibility = if (paired) View.VISIBLE else View.GONE
    }
}

internal class TransferScreen(context: Context, share: ShareCard, files: DesktopFilesCard,
    openPairing: () -> Unit, onTabChange: () -> Unit) {
    val content = AppStyle.verticalList(context)
    private val unpaired = AppStyle.card(context).apply {
        addView(AppStyle.label(context, "Pair a PC to send or receive."))
        addView(Button(context).apply {
            text = "Pair a PC"
            setOnClickListener { openPairing() }
        }, LinearLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT))
        AppStyle.styleTree(this)
    }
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
        content.addView(unpaired)
        content.addView(sending)
        content.addView(receiving)
        show(false)
    }

    fun update(isPaired: Boolean) {
        unpaired.visibility = if (isPaired) View.GONE else View.VISIBLE
    }

    fun show(receive: Boolean) {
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
