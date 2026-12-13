package org.linkdeck.app.ui

import android.content.ClipData
import android.content.ClipboardManager
import android.content.res.ColorStateList
import android.net.Uri
import android.os.SystemClock
import android.provider.OpenableColumns
import android.text.TextUtils
import android.text.InputFilter
import android.text.format.Formatter
import android.view.View
import android.view.ViewGroup
import android.widget.Button
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.ProgressBar
import android.widget.TextView
import org.linkdeck.app.R
import org.linkdeck.app.pairing.UploadJournal
import org.linkdeck.app.pairing.PairingClient
import org.linkdeck.app.pairing.TrustedDesktop

/** Sends text, links and shared files to the PC and receives text back. */
internal class ShareCard(private val host: ScreenHost) {
    private val context = host.activity
    val card = AppStyle.verticalList(context)
    val clipboard = ClipboardCard(host)
    private val textCard = AppStyle.card(context, "Text or link")
    private val fileCard = AppStyle.card(context, context.getString(R.string.files_to_pc))
    val receivedCard: LinearLayout = AppStyle.card(context, "Text and links from PC")
    private val uploads = UploadJournal(context)
    var reviewMime: String? = null
        private set
    var pendingReview: List<Uri> = emptyList()
        private set
    private val transferRows = AppStyle.verticalList(context)
    private val incomingShares = AppStyle.verticalList(context)
    private val sharedText = EditText(context).apply {
        hint = "Enter text or paste a link"
        minLines = 3
        maxLines = 7
        filters = arrayOf(InputFilter.LengthFilter(MAX_TEXT_BYTES))
    }

    init {
        val interrupted = uploads.hasPending()
        transferRows.addView(AppStyle.label(context, context.getString(
            if (interrupted) R.string.files_share_again else R.string.files_share_help)))
        fileCard.addView(transferRows)
        card.addView(textCard)
        card.addView(clipboard.view)
        card.addView(fileCard, if (interrupted) 0 else 2)
        textCard.addView(sharedText, ViewGroup.LayoutParams.MATCH_PARENT,
            ViewGroup.LayoutParams.WRAP_CONTENT)
        textCard.addView(Button(context).apply {
            text = "Paste into draft"
            setOnClickListener {
                sharedText.requestFocus()
                if (!sharedText.onTextContextMenuItem(android.R.id.pasteAsPlainText))
                    host.showStatus("Copy some text first")
            }
        })
        textCard.addView(Button(context).apply {
            text = context.getString(R.string.files_send_text)
            tag = AppStyle.PRIMARY_ACTION_TAG
            setOnClickListener { sendText() }
        })
        receivedCard.addView(Button(context).apply {
            text = "Check for text and links"
            setOnClickListener { checkDesktopShares() }
        })
        receivedCard.addView(incomingShares)
    }

    /** Places text received from Android Share in the field for review. */
    fun showSharedText(value: String) {
        sharedText.setText(value)
    }

    fun showTextFirst() {
        if (card.indexOfChild(textCard) != 0) {
            card.removeView(textCard)
            card.addView(textCard, 0)
        }
    }

    fun draftText(): String = sharedText.text.toString()

    /** Lists items received from Android Share behind one explicit Send button. */
    fun offerSharedItems(shared: List<Uri>, sharedMime: String?) {
        reviewMime = sharedMime
        pendingReview = shared
        card.removeView(fileCard)
        card.addView(fileCard, 0)
        transferRows.removeAllViews()
        for (uri in shared.take(3)) {
            val label = AppStyle.label(context, context.getString(R.string.files_selected),
                16f, AppStyle.text, medium = true).apply {
                isAccessibilityHeading = true
                maxLines = 2
                ellipsize = TextUtils.TruncateAt.END
                setPadding(0, 0, 0, AppStyle.dp(context, 6))
            }
            transferRows.addView(label)
            host.runInBackground {
                val info = runCatching {
                    context.contentResolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME,
                        OpenableColumns.SIZE), null, null, null)?.use { cursor ->
                        if (!cursor.moveToFirst()) return@use null
                        val name = cursor.getString(0)?.take(240)?.replace(Regex("[\\p{Cntrl}]"), " ")
                            ?: return@use null
                        if (cursor.isNull(1) || cursor.getLong(1) < 0) name
                        else context.getString(R.string.files_name_size, name,
                            Formatter.formatShortFileSize(context, cursor.getLong(1)))
                    }
                }.getOrNull()
                if (info != null) context.runOnUiThread { label.text = info }
            }
        }
        if (shared.size > 3) transferRows.addView(AppStyle.label(context,
            context.getString(R.string.files_more, shared.size - 3)))
        transferRows.addView(AppStyle.label(context, context.getString(R.string.files_approval)))

        transferRows.addView(Button(context).apply {
            text = context.resources.getQuantityString(R.plurals.files_send, shared.size, shared.size)
            tag = AppStyle.PRIMARY_ACTION_TAG
            setOnClickListener {
                if (!host.localNetworkReady()) return@setOnClickListener
                sendSharedUris(shared, sharedMime)
            }
        })
        AppStyle.styleTree(transferRows)
    }

    private fun sendText() {
        if (!host.localNetworkReady()) return
        val desktop = host.trustedStore.current()
        val value = sharedText.text.toString().trim()
        if (desktop == null) {
            host.showStatus("Pair a PC before sending")
            return
        }
        if (value.isEmpty() || value.toByteArray().size > MAX_TEXT_BYTES) {
            host.showStatus("Enter text or a link up to 16 KiB")
            return
        }
        val kind = if (Regex("^https?://\\S+$", RegexOption.IGNORE_CASE).matches(value))
            "url" else "text"
        host.showStatus("Sending shared content securely…")
        host.runInBackground {
            try {
                PairingClient().shareText(desktop, value, kind)
                host.activity.runOnUiThread { host.showStatus("Shared content saved on desktop") }
            } catch (failure: Exception) {
                host.activity.runOnUiThread {
                    host.showStatus("Sharing failed: ${failure.message ?: "connection error"}")
                }
            }
        }
    }

    private fun checkDesktopShares() {
        if (!host.localNetworkReady()) return
        val desktop = host.trustedStore.current()
        if (desktop == null) {
            host.showStatus("Pair a desktop first")
            return
        }
        host.showStatus("Checking desktop shares…")
        host.runInBackground {
            try {
                val items = PairingClient().fetchDesktopShares(desktop)
                host.activity.runOnUiThread { showDesktopShares(desktop, items) }
            } catch (failure: Exception) {
                host.activity.runOnUiThread {
                    host.showStatus(
                        "Cannot fetch desktop shares: ${failure.message ?: "network error"}")
                }
            }
        }
    }

    private fun showDesktopShares(desktop: TrustedDesktop, items: List<PairingClient.DesktopShare>) {
        incomingShares.removeAllViews()
        host.showStatus(if (items.isEmpty()) "No shares are waiting on the desktop"
            else "${items.size} shared item(s) waiting")
        for (item in items) {
            incomingShares.addView(TextView(context).apply {
                text = item.text
                maxLines = 3
            })
            incomingShares.addView(Button(context).apply {
                text = "Copy and acknowledge"
                setOnClickListener {
                    context.getSystemService(ClipboardManager::class.java).setPrimaryClip(
                        ClipData.newPlainText("LinkDeck share", item.text))
                    isEnabled = false
                    host.runInBackground {
                        try {
                            PairingClient().acknowledgeDesktopShare(desktop, item.id)
                            host.activity.runOnUiThread { host.showStatus("Copied from desktop") }
                        } catch (failure: Exception) {
                            host.activity.runOnUiThread {
                                host.showStatus(
                                    "Copied; desktop acknowledgement failed and may reappear")
                            }
                        }
                    }
                }
            })
        }
        AppStyle.styleTree(incomingShares)
    }

    private fun sendSharedUris(uris: List<Uri>, sharedMime: String?) {
        val target = host.trustedStore.current()
        if (target == null) {
            host.showStatus("Pair a desktop first, then share again")
            return
        }
        pendingReview = emptyList()
        transferRows.removeAllViews()
        for (uri in uris.take(MAX_SHARED_ITEMS)) {
            val name = AppStyle.label(context, context.getString(R.string.files_preparing),
                16f, AppStyle.text, medium = true).apply {
                isAccessibilityHeading = true
                setPadding(0, AppStyle.dp(context, 8), 0, 0)
            }
            val progress = AppStyle.label(context)
            val bar = ProgressBar(context, null, android.R.attr.progressBarStyleHorizontal).apply {
                visibility = View.GONE
                progressTintList = ColorStateList.valueOf(AppStyle.accent)
                progressBackgroundTintList = ColorStateList.valueOf(AppStyle.border)
            }
            val retry = Button(context).apply {
                text = "Retry transfer"
                visibility = View.GONE
            }
            transferRows.addView(name)
            transferRows.addView(progress)
            transferRows.addView(bar)
            transferRows.addView(retry)
            host.runInBackground {
                try {
                    val mime = context.contentResolver.getType(uri) ?: sharedMime.orEmpty()
                    val purpose = if (mime.startsWith("image/") || mime.startsWith("video/"))
                        "photo" else "file"
                    val prepared = PairingClient().prepareDocument(context, uri, purpose)
                    host.activity.runOnUiThread {
                        name.text = prepared.fileName
                        progress.setText(R.string.files_wait_approval)
                        retry.setOnClickListener {
                            retry.visibility = View.GONE
                            progress.setText(R.string.files_wait_approval)
                            host.runInBackground { transfer(target, prepared, progress, bar, retry) }
                        }
                    }
                    transfer(target, prepared, progress, bar, retry)
                } catch (failure: Exception) {
                    host.activity.runOnUiThread {
                        name.setText(R.string.files_prepare_error)
                        progress.text = "Could not prepare share: ${failure.message ?: "read error"}"
                    }
                }
            }
        }
        host.showStatus("")
        AppStyle.styleTree(transferRows)
    }

    /** Runs on a background thread; reports progress at most four times a second. */
    private fun transfer(target: TrustedDesktop, document: PairingClient.PreparedDocument,
        progress: TextView, bar: ProgressBar, retry: Button) {
        val desktop = host.trustedStore.current()
        if (desktop == null || desktop.deviceId != target.deviceId ||
            desktop.certificateSha256 != target.certificateSha256) {
            host.activity.runOnUiThread { progress.setText(R.string.files_changed) }
            return
        }
        try {
            var lastUpdate = 0L
            val savedName = uploads.send(desktop, document) { prepared ->
                PairingClient().sendDocument(context, desktop, prepared) { sent, total ->
                    val now = SystemClock.elapsedRealtime()
                    if (now - lastUpdate >= 250 || sent == total) {
                        lastUpdate = now
                        host.activity.runOnUiThread {
                            bar.visibility = View.VISIBLE
                            bar.progress = if (total == 0L) 100 else (sent * 100 / total).toInt()
                            progress.text = context.getString(R.string.files_progress,
                                Formatter.formatShortFileSize(context, sent),
                                Formatter.formatShortFileSize(context, total))
                        }
                    }
                }
            }
            host.activity.runOnUiThread {
                bar.visibility = View.GONE
                progress.text = if (document.purpose == "photo")
                    "$savedName imported to desktop Pictures/LinkDeck"
                else "$savedName saved in the desktop inbox"
                retry.visibility = View.GONE
            }
        } catch (failure: Exception) {
            host.activity.runOnUiThread {
                bar.visibility = View.GONE
                progress.text = failure.message ?: context.getString(R.string.files_send_error)
                retry.visibility = if (failure is PairingClient.OfferRejected) View.GONE else View.VISIBLE
            }
        }
    }

    companion object {
        const val MAX_TEXT_BYTES = 16384
        const val MAX_SHARED_ITEMS = 20
    }
}
