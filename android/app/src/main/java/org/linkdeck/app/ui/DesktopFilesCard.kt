package org.linkdeck.app.ui

import android.Manifest
import android.app.AlertDialog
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
import org.linkdeck.app.pairing.DownloadQueue
import org.linkdeck.app.pairing.DownloadJob.Phase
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
    private val downloads = DownloadQueue.get(context)
    private val rows = mutableMapOf<String, (DownloadQueue.Status) -> Unit>()
    private val listener: (String, DownloadQueue.Status) -> Unit = { id, state ->
        rows[id]?.invoke(state)
    }

    fun release() = downloads.remove(listener)

    init {
        downloads.observe(listener)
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
        if (!refreshButton.isEnabled || !host.localNetworkReady()) return
        val desktop = host.trustedStore.current() ?: return
        refreshButton.isEnabled = false
        val approved = downloads.pending(desktop).map { it.file }
        showDesktopFiles(desktop, approved)
        summary.text = context.getString(R.string.files_checking)
        host.runInBackground {
            val result = try {
                val queued = PairingClient().fetchDesktopFiles(desktop)
                downloads.reconcile(desktop, queued)
                Result.success(queued)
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

    private fun showDesktopFiles(desktop: TrustedDesktop, queued: List<PairingClient.DesktopFile>) {
        rows.clear()
        files.removeAllViews()
        summary.text = if (queued.isEmpty()) context.getString(R.string.files_none)
            else context.resources.getQuantityString(R.plurals.files_waiting, queued.size, queued.size)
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
            val save = Button(context)
            row.addView(progress)
            row.addView(bar)
            row.addView(save)
            fun start(confirm: Boolean = false) {
                if (host.trustedStore.current() != desktop) {
                    refresh()
                    return
                }
                try {
                    downloads.approve(desktop, file, confirm)
                } catch (_: Exception) {
                    progress.setText(R.string.files_start_error)
                }
            }
            fun render(state: DownloadQueue.Status) {
                val busy = state.busy
                val downloading = state.phase == Phase.DOWNLOAD
                bar.visibility = if ((downloading && busy) ||
                    (state.phase == Phase.PAUSED && state.received > 0)) View.VISIBLE else View.GONE
                bar.progress = if (file.size == 0L) 100 else (state.received * 100 / file.size).toInt()
                val total = Formatter.formatShortFileSize(context, file.size)
                progress.text = when (state.phase) {
                    Phase.DOWNLOAD -> if (busy) context.getString(R.string.files_progress,
                        Formatter.formatShortFileSize(context, state.received), total)
                        else context.getString(if (host.trustedStore.autoConnectEnabled())
                            R.string.files_waiting_pc else R.string.files_manual_resume)
                    Phase.PAUSED -> context.getString(R.string.files_paused,
                        context.getString(R.string.files_progress,
                            Formatter.formatShortFileSize(context, state.received), total))
                    Phase.PUBLISHING -> context.getString(if (busy) R.string.files_verify
                        else R.string.files_check_folder)
                    Phase.CONFIRM -> context.getString(if (busy) R.string.files_confirming
                        else R.string.files_reconnect)
                    null -> state.savedName?.let { context.getString(R.string.files_saved, it) } ?: total
                }
                save.visibility = if (state.savedName == null && (!busy || downloading))
                    View.VISIBLE else View.GONE
                val tag = if (downloading) AppStyle.INLINE_ACTION_TAG else AppStyle.PRIMARY_ACTION_TAG
                if (save.tag != tag) {
                    save.tag = tag
                    AppStyle.styleTree(save)
                }
                save.setText(when (state.phase) {
                    Phase.DOWNLOAD -> if (busy) R.string.files_pause else R.string.files_stop_retry
                    Phase.PAUSED -> R.string.files_resume
                    Phase.CONFIRM -> R.string.files_retry_confirm
                    Phase.PUBLISHING -> R.string.files_review_save
                    null -> R.string.files_save
                })
                save.setOnClickListener {
                    when (state.phase) {
                        Phase.DOWNLOAD -> downloads.pause(file.id)
                        Phase.PUBLISHING -> AlertDialog.Builder(context)
                            .setTitle(R.string.files_review_save)
                            .setMessage(R.string.files_check_folder)
                            .setPositiveButton(R.string.files_already_saved) { _, _ -> start(true) }
                            .setNegativeButton(R.string.files_retry) { _, _ -> start() }
                            .setNeutralButton(android.R.string.cancel, null).show()
                        else -> start()
                    }
                }
            }
            rows[file.id] = ::render
            render(downloads.status(desktop, file))
        }
    }
}
