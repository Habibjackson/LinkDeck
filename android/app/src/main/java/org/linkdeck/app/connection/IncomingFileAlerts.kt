package org.linkdeck.app.connection

import android.Manifest
import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.os.Build
import android.text.format.Formatter
import org.linkdeck.app.MainActivity
import org.linkdeck.app.R
import org.linkdeck.app.pairing.PairingClient

internal enum class FileAlertChange { KEEP, SHOW, UPDATE, CANCEL }

// A dismissal stays dismissed until a new ID arrives, even after reconnecting.
internal fun fileAlertChange(previous: Set<String>, waiting: Set<String>,
    visible: Boolean): FileAlertChange = when {
    waiting.isEmpty() && visible -> FileAlertChange.CANCEL
    waiting.any { it !in previous } -> FileAlertChange.SHOW
    visible && waiting != previous -> FileAlertChange.UPDATE
    else -> FileAlertChange.KEEP
}

internal class IncomingFileAlerts(private val context: Context) {
    private val manager = context.getSystemService(NotificationManager::class.java)
    private val preferences = context.getSharedPreferences("incoming-file-alerts", Context.MODE_PRIVATE)
    private var stopped = false

    init {
        manager.createNotificationChannel(NotificationChannel(CHANNEL, context.getString(R.string.files_title),
            NotificationManager.IMPORTANCE_DEFAULT).apply {
            description = context.getString(R.string.files_description)
        })
    }

    fun enabled(): Boolean = manager.areNotificationsEnabled()
        && manager.getNotificationChannel(CHANNEL)?.importance != NotificationManager.IMPORTANCE_NONE

    @Synchronized fun update(deviceId: String, files: List<PairingClient.DesktopFile>) {
        if (stopped || !enabled()) return
        val previous = preferences.getStringSet("seen", emptySet()).orEmpty()
        val waiting = files.mapTo(mutableSetOf()) { "$deviceId/${it.id}" }
        if (previous == waiting) return
        val visible = manager.activeNotifications.any { it.id == ID }
        when (val change = fileAlertChange(previous, waiting, visible)) {
            FileAlertChange.CANCEL -> manager.cancel(ID)
            FileAlertChange.KEEP -> Unit
            else -> {
                if (Build.VERSION.SDK_INT >= 33 && context.checkSelfPermission(
                        Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED) return
                val review = PendingIntent.getActivity(context, 3,
                    Intent(context, MainActivity::class.java).setAction(REVIEW_FILES)
                        .addFlags(Intent.FLAG_ACTIVITY_CLEAR_TOP or Intent.FLAG_ACTIVITY_SINGLE_TOP),
                    PendingIntent.FLAG_IMMUTABLE)
                val size = Formatter.formatShortFileSize(context, files.sumOf { it.size })
                val title = context.resources.getQuantityString(R.plurals.files_ready,
                    files.size, files.size)
                val notification = Notification.Builder(context, CHANNEL)
                    .setSmallIcon(android.R.drawable.stat_sys_download_done)
                    .setContentTitle(title)
                    .setContentText(context.getString(R.string.files_review, size))
                    .setContentIntent(review)
                    .setVisibility(Notification.VISIBILITY_PRIVATE)
                    .setAutoCancel(true)
                    .setOnlyAlertOnce(change == FileAlertChange.UPDATE)
                    .build()
                try {
                    manager.notify(ID, notification)
                } catch (_: SecurityException) {
                    // Notification permission can be withdrawn while polling.
                    return
                }
            }
        }
        preferences.edit().putStringSet("seen", waiting).apply()
    }

    @Synchronized fun stop() {
        stopped = true
        manager.cancel(ID)
    }

    companion object {
        const val REVIEW_FILES = "org.linkdeck.app.REVIEW_FILES"
        const val CHANNEL = "linkdeck-incoming-files"
        private const val ID = 3
    }
}
