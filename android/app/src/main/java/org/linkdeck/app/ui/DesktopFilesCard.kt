package org.linkdeck.app.ui

import android.Manifest
import android.app.NotificationManager
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.content.res.ColorStateList
import android.os.Build
import android.provider.Settings
import android.text.TextUtils
import android.text.format.Formatter
import android.view.View
import android.widget.Button
import android.widget.LinearLayout
import android.widget.ProgressBar
import android.widget.TextView
import org.linkdeck.app.R
import org.linkdeck.app.connection.IncomingFileAlerts
import org.linkdeck.app.pairing.PairingClient
import org.linkdeck.app.pairing.PhoneSaveDestination
import org.linkdeck.app.pairing.TrustedDesktop

/** Downloads files queued on the PC and chooses where the phone saves them. */
internal class DesktopFilesCard(private val host: ScreenHost) {
    private val context = host.activity
    val card: LinearLayout = AppStyle.card(context, context.getString(R.string.files_title))
    private val saveFolderStatus = TextView(context).apply { text = saveFolderLabel() }
    private val files = AppStyle.verticalList(context)

    private val alerts = IncomingFileAlerts(context)
    private val summary = AppStyle.label(context, context.getString(R.string.files_check))
    private val refreshButton = Button(context).apply {
        text = context.getString(R.string.files_refresh)
        tag = AppStyle.INLINE_ACTION_TAG
        setOnClickListener { refresh() }
    }
    private val alertHint = AppStyle.label(context)
    private val alertButton = Button(context).apply {
        setOnClickListener { configureAlerts() }
    }
    private var saving = 0
    private var refreshAfterSave = false

    init {
        card.addView(AppStyle.accessRow(summary, refreshButton))
        card.addView(saveFolderStatus)
        card.addView(files)
        card.addView(alertHint.apply {
            setPadding(0, AppStyle.dp(context, 12), 0, 0)
        })
        card.addView(alertButton)
        val downloadSettings = AppStyle.verticalList(context).apply {
            setPadding(0, AppStyle.dp(context, 12), 0, 0)
        }
        downloadSettings.addView(Button(context).apply {
            text = context.getString(R.string.files_manage)
            setOnClickListener { configureAlerts() }
        })
        downloadSettings.addView(Button(context).apply {
            text = context.getString(R.string.files_folder)
            setOnClickListener {
                host.activity.startActivityForResult(Intent(Intent.ACTION_OPEN_DOCUMENT_TREE),
                    RequestCodes.SAVE_FOLDER)
            }
        })
        downloadSettings.addView(Button(context).apply {
            text = context.getString(R.string.files_default)
            setOnClickListener {
                try {
                    PhoneSaveDestination(context).useDefault()
                    saveFolderStatus.text = saveFolderLabel()
                    host.showStatus("Desktop files will save to Downloads/LinkDeck")
                } catch (failure: Exception) {
                    host.showStatus(
                        "Could not reset save folder: ${failure.message ?: "storage error"}")
                }
            }
        })
        downloadSettings.addView(Button(context).apply {
            text = context.getString(R.string.files_discard)
            tag = AppStyle.DANGER_ACTION_TAG
            setOnClickListener { discardIncompleteDownloads(this) }
        })
        AppStyle.disclosure(card, context.getString(R.string.files_settings), context.getString(R.string.files_collapse), downloadSettings)
    }

    /** Handles the folder returned by the system document picker. */
    fun onSaveFolderChosen(data: Intent?) {
        val folder = data?.data ?: return
        try {
            PhoneSaveDestination(context).useFolder(folder, data.flags)
            saveFolderStatus.text = saveFolderLabel()
            host.showStatus("Custom phone save folder selected")
        } catch (failure: Exception) {
            host.showStatus("Could not use folder: ${failure.message ?: "permission error"}")
        }
    }

    private fun saveFolderLabel(): String =
        if (PhoneSaveDestination(context).hasCustomFolder())
            context.getString(R.string.files_custom)
        else context.getString(R.string.files_downloads)

    fun updateAlerts() {
        val keepConnected = host.trustedStore.autoConnectEnabled()
        val enabled = alerts.enabled()
        alertHint.text = when {
            !keepConnected -> context.getString(R.string.files_keep)
            enabled -> context.getString(R.string.files_enabled)
            else -> context.getString(R.string.files_offer)
        }
        alertButton.visibility = if (enabled || !keepConnected) View.GONE else View.VISIBLE
        alertButton.text = if (shouldRequestAlerts()) context.getString(R.string.files_enable) else context.getString(R.string.files_permission)
    }

    private fun shouldRequestAlerts(): Boolean = Build.VERSION.SDK_INT >= 33 &&
        context.checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED &&
        !context.getSharedPreferences("file-alert-permission", Context.MODE_PRIVATE)
            .getBoolean("asked", false)

    private fun configureAlerts() {
        if (Build.VERSION.SDK_INT >= 33 && shouldRequestAlerts()) {
            context.requestPermissions(arrayOf(Manifest.permission.POST_NOTIFICATIONS),
                RequestCodes.FILE_ALERTS)
            return
        }
        val manager = context.getSystemService(NotificationManager::class.java)
        val settings = if (manager.areNotificationsEnabled())
            Intent(Settings.ACTION_CHANNEL_NOTIFICATION_SETTINGS)
                .putExtra(Settings.EXTRA_CHANNEL_ID, IncomingFileAlerts.CHANNEL)
        else Intent(Settings.ACTION_APP_NOTIFICATION_SETTINGS)
        context.startActivity(settings.putExtra(Settings.EXTRA_APP_PACKAGE, context.packageName))
    }

    fun onAlertPermissionResult() {
        context.getSharedPreferences("file-alert-permission", Context.MODE_PRIVATE)
            .edit().putBoolean("asked", true).apply()
        updateAlerts()
        if (!alerts.enabled()) host.showStatus(context.getString(R.string.files_denied))
    }

    fun refresh() {
        updateAlerts()
        if (saving > 0) {
            refreshAfterSave = true
            return
        }
        if (!refreshButton.isEnabled || !host.localNetworkReady()) return
        val desktop = host.trustedStore.current() ?: return
        refreshButton.isEnabled = false
        files.removeAllViews()
        summary.text = context.getString(R.string.files_checking)
        host.runInBackground {
            val result = try {
                Result.success(PairingClient().fetchDesktopFiles(desktop))
            } catch (error: Exception) {
                Result.failure(error)
            }
            host.activity.runOnUiThread {
                if (context.isDestroyed) return@runOnUiThread
                refreshButton.isEnabled = true
                if (host.trustedStore.current() != desktop) {
                    summary.text = context.getString(R.string.files_changed)
                    return@runOnUiThread
                }
                result.onSuccess { showDesktopFiles(desktop, it) }
                    .onFailure { summary.text = context.getString(R.string.files_offline) }
            }
        }
    }

    private fun discardIncompleteDownloads(button: Button) {
        button.isEnabled = false
        host.showStatus("Clearing incomplete phone downloads…")
        host.runInBackground {
            try {
                val cleared = PairingClient().clearIncompleteDownloads(context)
                host.activity.runOnUiThread {
                    host.showStatus("Discarded ${cleared.files} incomplete download(s) " +
                        "and freed ${cleared.bytes} bytes")
                    button.isEnabled = true
                }
            } catch (failure: Exception) {
                host.activity.runOnUiThread {
                    host.showStatus("Cannot clear incomplete downloads: " +
                        (failure.message ?: "storage error"))
                    button.isEnabled = true
                }
            }
        }
    }

    // A file is remembered as saved until the desktop acknowledges it, so a
    // failed acknowledgement retries without downloading the file again.
    @Synchronized private fun savedFileIds(): MutableSet<String> =
        context.getSharedPreferences(SAVED_FILES, Context.MODE_PRIVATE)
            .getStringSet("ids", emptySet())?.toMutableSet() ?: mutableSetOf()

    @Synchronized private fun markFileSaved(id: String, saved: Boolean) {
        val ids = savedFileIds()
        if (saved) ids.add(id) else ids.remove(id)
        require(context.getSharedPreferences(SAVED_FILES, Context.MODE_PRIVATE).edit()
            .putStringSet("ids", ids).commit()) { "Cannot persist saved-file state" }
    }

    private fun showDesktopFiles(desktop: TrustedDesktop, queued: List<PairingClient.DesktopFile>) {
        files.removeAllViews()
        summary.text = if (queued.isEmpty()) context.getString(R.string.files_none)
            else context.resources.getQuantityString(R.plurals.files_waiting, queued.size, queued.size)
        val saved = savedFileIds()
        for (file in queued) {
            val row = AppStyle.verticalList(context).apply {
                val inset = AppStyle.dp(context, 14)
                setPadding(inset, inset, inset, inset)
                background = AppStyle.shape(context, AppStyle.canvas, 16)
            }
            files.addView(row, LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT,
                LinearLayout.LayoutParams.WRAP_CONTENT).apply { topMargin = AppStyle.dp(context, 12) })
            row.addView(AppStyle.label(context, file.fileName, 16f, AppStyle.text, medium = true).apply {
                maxLines = 2
                ellipsize = TextUtils.TruncateAt.END
                isAccessibilityHeading = true
            })
            val progress = AppStyle.label(context, Formatter.formatShortFileSize(context, file.size))
            val bar = ProgressBar(context, null, android.R.attr.progressBarStyleHorizontal).apply {
                visibility = View.GONE
                progressTintList = ColorStateList.valueOf(AppStyle.accent)
                progressBackgroundTintList = ColorStateList.valueOf(AppStyle.border)
            }
            val save = Button(context).apply {
                tag = AppStyle.PRIMARY_ACTION_TAG
                text = if (file.id in saved) context.getString(R.string.files_confirm) else context.getString(R.string.files_save)
            }
            row.addView(progress)
            row.addView(bar)
            row.addView(save)
            save.setOnClickListener {
                if (host.trustedStore.current() != desktop) {
                    refresh()
                    return@setOnClickListener
                }
                saving++
                refreshButton.isEnabled = false
                save.isEnabled = false
                save.text = if (file.id in savedFileIds()) context.getString(R.string.files_confirming) else context.getString(R.string.files_saving)
                host.runInBackground {
                    try {
                        saveAndAcknowledge(desktop, file, progress, bar, save)
                    } finally {
                        context.runOnUiThread {
                            bar.visibility = View.GONE
                            saving--
                            if (saving == 0 && !context.isDestroyed) {
                                refreshButton.isEnabled = true
                                if (refreshAfterSave) {
                                    refreshAfterSave = false
                                    refresh()
                                }
                            }
                        }
                    }
                }
            }
        }
        AppStyle.styleTree(files)
    }

    /** Runs on a background thread: download, publish, then acknowledge. */
    private fun saveAndAcknowledge(desktop: TrustedDesktop, file: PairingClient.DesktopFile,
        progress: TextView, bar: ProgressBar, save: Button) {
        try {
            var savedName = file.fileName
            if (!savedFileIds().contains(file.id)) {
                var lastPercent = -1
                val ready = PairingClient().downloadDesktopFile(context, desktop, file) {
                    received, total ->
                    val percent = if (total == 0L) 100 else (received * 100 / total).toInt()
                    if (percent == lastPercent) return@downloadDesktopFile
                    lastPercent = percent
                    host.activity.runOnUiThread {
                        bar.visibility = View.VISIBLE
                        bar.progress = percent
                        progress.text = if (received == total) context.getString(R.string.files_verify)
                        else context.getString(R.string.files_progress,
                            Formatter.formatShortFileSize(context, received),
                            Formatter.formatShortFileSize(context, total))
                    }
                }
                savedName = PairingClient().publishDesktopFile(context, file, ready)
                markFileSaved(file.id, true)
            }
            try {
                PairingClient().acknowledgeDesktopFile(desktop, file.id)
                markFileSaved(file.id, false)
                PairingClient().clearVerifiedDownload(context, file.id)
                host.activity.runOnUiThread {
                    progress.text = context.getString(R.string.files_saved, savedName)
                    save.visibility = View.GONE
                }
            } catch (failure: Exception) {
                host.activity.runOnUiThread {
                    progress.text = context.getString(R.string.files_reconnect)
                    save.text = context.getString(R.string.files_retry_confirm)
                    save.isEnabled = true
                }
            }
        } catch (failure: Exception) {
            host.activity.runOnUiThread {
                progress.text = failure.message ?: context.getString(R.string.files_failed)
                save.text = context.getString(R.string.files_retry)
                save.isEnabled = true
            }
        }
    }

    private companion object {
        const val SAVED_FILES = "saved_desktop_files"
    }
}
