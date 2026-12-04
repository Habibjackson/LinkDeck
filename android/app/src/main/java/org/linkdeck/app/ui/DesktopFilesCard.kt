package org.linkdeck.app.ui

import android.content.Context
import android.content.Intent
import android.view.View
import android.widget.Button
import android.widget.LinearLayout
import android.widget.TextView
import org.linkdeck.app.pairing.PairingClient
import org.linkdeck.app.pairing.PhoneSaveDestination
import org.linkdeck.app.pairing.TrustedDesktop

/** Downloads files queued on the PC and chooses where the phone saves them. */
internal class DesktopFilesCard(private val host: ScreenHost) {
    private val context = host.activity
    val card: LinearLayout = AppStyle.card(context, "Files from PC")
    private val saveFolderStatus = TextView(context).apply { text = saveFolderLabel() }
    private val files = AppStyle.verticalList(context)

    init {
        card.addView(Button(context).apply {
            text = "Check for files"
            tag = AppStyle.PRIMARY_ACTION_TAG
            setOnClickListener { checkDesktopFiles() }
        })
        card.addView(files)
        val downloadSettings = AppStyle.verticalList(context).apply {
            setPadding(0, AppStyle.dp(context, 12), 0, 0)
        }
        downloadSettings.addView(saveFolderStatus)
        downloadSettings.addView(Button(context).apply {
            text = "Choose save folder"
            setOnClickListener {
                host.activity.startActivityForResult(Intent(Intent.ACTION_OPEN_DOCUMENT_TREE),
                    RequestCodes.SAVE_FOLDER)
            }
        })
        downloadSettings.addView(Button(context).apply {
            text = "Restore default folder"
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
            text = "Discard incomplete phone downloads"
            tag = AppStyle.DANGER_ACTION_TAG
            setOnClickListener { discardIncompleteDownloads(this) }
        })
        AppStyle.disclosure(card, "Download settings", "Hide download settings", downloadSettings)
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
            "Saves to your selected folder"
        else "Saves to Downloads/LinkDeck"

    private fun checkDesktopFiles() {
        if (!host.localNetworkReady()) return
        val desktop = host.trustedStore.current()
        if (desktop == null) {
            host.showStatus("Pair a desktop first")
            return
        }
        host.showStatus("Checking queued files…")
        host.runInBackground {
            try {
                val queued = PairingClient().fetchDesktopFiles(desktop)
                host.activity.runOnUiThread { showDesktopFiles(desktop, queued) }
            } catch (failure: Exception) {
                host.activity.runOnUiThread {
                    host.showStatus(
                        "Cannot check desktop files: ${failure.message ?: "network error"}")
                }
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
        host.showStatus(if (queued.isEmpty()) "No desktop files are waiting"
            else "${queued.size} desktop file(s) waiting")
        for (file in queued) {
            val progress = TextView(context).apply {
                text = "${file.fileName} · ${file.size} bytes"
                maxLines = 2
            }
            val save = Button(context).apply {
                text = if (savedFileIds().contains(file.id)) "Confirm saved file"
                    else if (PhoneSaveDestination(context).hasCustomFolder())
                        "Save to selected folder"
                    else "Save to Downloads/LinkDeck"
            }
            files.addView(progress)
            files.addView(save)
            save.setOnClickListener {
                save.isEnabled = false
                host.runInBackground { saveAndAcknowledge(desktop, file, progress, save) }
            }
        }
        AppStyle.styleTree(files)
    }

    /** Runs on a background thread: download, publish, then acknowledge. */
    private fun saveAndAcknowledge(desktop: TrustedDesktop, file: PairingClient.DesktopFile,
        progress: TextView, save: Button) {
        try {
            var savedName = file.fileName
            if (!savedFileIds().contains(file.id)) {
                val ready = PairingClient().downloadDesktopFile(context, desktop, file) {
                    received, total ->
                    host.activity.runOnUiThread {
                        progress.text = "${file.fileName}: $received / $total bytes"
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
                    progress.text = "$savedName saved on phone"
                    save.visibility = View.GONE
                }
            } catch (failure: Exception) {
                host.activity.runOnUiThread {
                    progress.text = "Saved on phone. Desktop acknowledgement failed: ${failure.message ?: "network error"}"
                    save.text = "Retry acknowledgement"
                    save.isEnabled = true
                }
            }
        } catch (failure: Exception) {
            host.activity.runOnUiThread {
                progress.text = "${file.fileName}: ${failure.message ?: "download failed"}"
                save.text = "Retry save"
                save.isEnabled = true
            }
        }
    }

    private companion object {
        const val SAVED_FILES = "saved_desktop_files"
    }
}
