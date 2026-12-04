package org.linkdeck.app.ui

import android.app.NotificationManager
import android.content.ComponentName
import android.content.Intent
import android.provider.Settings
import android.view.View
import android.widget.Button
import android.widget.CheckBox
import android.widget.LinearLayout
import android.widget.Switch
import android.widget.TextView
import org.linkdeck.app.notifications.LinkDeckNotificationListener
import org.linkdeck.app.notifications.NotificationPreferences

/** Notification-listener access, the forwarding switch and the per-app filter. */
internal class NotificationsCard(private val host: ScreenHost) {
    private val context = host.activity
    val card: LinearLayout = AppStyle.card(context, "Forward to PC")
    private val accessStatus = TextView(context)
    private val apps = AppStyle.verticalList(context)
    private val appSelection = AppStyle.verticalList(context)
    private val accessButton = Button(context).apply {
        setOnClickListener {
            context.startActivity(Intent(Settings.ACTION_NOTIFICATION_LISTENER_SETTINGS))
        }
    }
    private val forwardingToggle = Switch(context).apply {
        text = "Forward notifications"
        setOnClickListener {
            val enabled = isChecked && hasAccess()
            NotificationPreferences(context).enabled = enabled
            refresh()
            host.showStatus(if (enabled) "Notifications can forward from selected apps"
                else "Notification forwarding is off")
        }
    }

    init {
        card.addView(accessStatus)
        card.addView(accessButton)
        card.addView(forwardingToggle)
        AppStyle.disclosure(appSelection, "Choose apps", "Hide apps", apps, ::renderApps)
        card.addView(appSelection)
    }

    /** Re-reads Android's listener grant; the user may have changed it in Settings. */
    fun refresh() {
        val granted = hasAccess()
        val preferences = NotificationPreferences(context)
        accessStatus.text = if (granted) "Only notifications from apps you select are forwarded."
            else "Grant Android notification access to choose which apps can forward alerts."
        accessButton.text = if (granted) "Manage Android access" else "Grant Android access"
        forwardingToggle.visibility = if (granted) View.VISIBLE else View.GONE
        if (!granted && preferences.enabled) preferences.enabled = false
        forwardingToggle.isChecked = granted && preferences.enabled
        appSelection.visibility = if (granted) View.VISIBLE else View.GONE
        if (granted && apps.visibility == View.VISIBLE) renderApps()
    }

    private fun hasAccess(): Boolean =
        context.getSystemService(NotificationManager::class.java)
            .isNotificationListenerAccessGranted(
                ComponentName(context, LinkDeckNotificationListener::class.java))

    private fun renderApps() {
        apps.removeAllViews()
        val preferences = NotificationPreferences(context)
        val appsByLabel = preferences.observedPackages().map { packageName ->
            val label = try {
                context.packageManager.getApplicationLabel(
                    context.packageManager.getApplicationInfo(packageName, 0)).toString()
            } catch (_: Exception) {
                packageName
            }
            label to packageName
        }.sortedBy { it.first.lowercase() }
        if (appsByLabel.isEmpty()) {
            apps.addView(TextView(context).apply {
                text = "Apps will appear here after they post a notification."
            })
            AppStyle.styleTree(apps)
            return
        }
        val labelCounts = appsByLabel.groupingBy { it.first }.eachCount()
        val allowed = preferences.allowedPackages()
        for ((label, packageName) in appsByLabel) {
            apps.addView(CheckBox(context).apply {
                text = if (labelCounts[label] == 1) label else "$label ($packageName)"
                isChecked = packageName in allowed
                setOnCheckedChangeListener { _, selected ->
                    preferences.setAllowed(packageName, selected)
                }
            })
        }
        AppStyle.styleTree(apps)
    }
}
