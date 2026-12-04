package org.linkdeck.app.ui

import android.content.Intent
import android.net.Uri
import android.os.Build
import android.provider.Settings
import android.widget.Button
import android.widget.LinearLayout
import android.widget.Switch
import android.widget.TextView
import org.linkdeck.app.connection.DesktopConnectionService
import org.linkdeck.app.connection.PhoneWallpaper

/** Do Not Disturb access and stopping a ring started from the PC. */
internal class PhoneControlsCard(host: ScreenHost) {
    private val context = host.activity
    val card: LinearLayout = AppStyle.card(context, "Sound and ringing")

    init {
        card.addView(TextView(context).apply {
            text = "Your PC can control media, change sound and ring this phone. Do Not Disturb requires Android access."
        })
        card.addView(Button(context).apply {
            text = "Allow Do Not Disturb access"
            setOnClickListener {
                context.startActivity(Intent(Settings.ACTION_NOTIFICATION_POLICY_ACCESS_SETTINGS))
            }
        })
        card.addView(Button(context).apply {
            text = "Stop ringing"
            setOnClickListener {
                context.startService(Intent(context, DesktopConnectionService::class.java)
                    .setAction(DesktopConnectionService.ACTION_STOP_RING))
            }
        })
    }
}

/** Opt-in sync of the phone wallpaper to the PC's phone preview. */
internal class WallpaperCard(private val host: ScreenHost) {
    private val context = host.activity
    val card: LinearLayout = AppStyle.card(context, "Phone wallpaper")
    private val status = TextView(context)

    init {
        card.addView(TextView(context).apply {
            text = if (Build.VERSION.SDK_INT >= 33)
                "Android requires All files access to read your wallpaper. LinkDeck uses it for the PC’s wallpaper preview."
            else "Show your wallpaper in the PC’s phone preview."
        })
        card.addView(Switch(context).apply {
            text = "Show wallpaper on PC"
            isChecked = PhoneWallpaper(context).enabled
            setOnCheckedChangeListener { _, checked ->
                PhoneWallpaper(context).enabled = checked
                updateStatus()
            }
        })
        card.addView(status)
        card.addView(Button(context).apply {
            text = "Allow wallpaper access"
            setOnClickListener {
                if (Build.VERSION.SDK_INT >= 33) {
                    context.startActivity(Intent(
                        Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION,
                        Uri.parse("package:${context.packageName}")))
                } else {
                    host.activity.requestPermissions(
                        arrayOf(android.Manifest.permission.READ_EXTERNAL_STORAGE),
                        RequestCodes.WALLPAPER_PERMISSION)
                }
            }
        })
    }

    fun updateStatus() {
        val wallpaper = PhoneWallpaper(context)
        status.text = if (!wallpaper.enabled) ""
            else if (!wallpaper.hasAccess()) "Allow wallpaper access below to sync the current image"
            else "Wallpaper preview will sync while connected. Live wallpapers cannot be copied."
        status.visibility = if (status.text.isEmpty()) android.view.View.GONE else android.view.View.VISIBLE
    }
}
