package org.linkdeck.app.ui

import android.content.ClipData
import android.content.ClipboardManager
import android.net.Uri
import android.os.SystemClock
import android.text.InputFilter
import android.view.View
import android.view.ViewGroup
import android.widget.Button
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.TextView
import org.linkdeck.app.pairing.PairingClient
import org.linkdeck.app.pairing.TrustedDesktop

/** Sends text, links and shared files to the PC and receives text back. */
internal class ShareCard(private val host: ScreenHost) {
    private val context = host.activity
    val card: LinearLayout = AppStyle.card(context, "Text or link")
    val receivedCard: LinearLayout = AppStyle.card(context, "Text and links from PC")
    private val transferRows = AppStyle.verticalList(context)
    private val incomingShares = AppStyle.verticalList(context)
    private val sharedText = EditText(context).apply {
        hint = "Enter text or paste a link"
        minLines = 3
        maxLines = 7
        filters = arrayOf(InputFilter.LengthFilter(MAX_TEXT_BYTES))
    }

    init {
        card.addView(transferRows)
        card.addView(sharedText, ViewGroup.LayoutParams.MATCH_PARENT,
            ViewGroup.LayoutParams.WRAP_CONTENT)
        card.addView(Button(context).apply {
            text = "Send to PC"
            tag = AppStyle.PRIMARY_ACTION_TAG
            setOnClickListener { sendText() }
        })
        receivedCard.addView(Button(context).apply {
            text = "Check for text and links"
            setOnClickListener { checkDesktopShares() }
        })
        receivedCard.addView(incomingShares)
        card.addView(TextView(context).apply {
            text = "To send files or photos, use Android’s Share menu and choose Send to PC."
            setPadding(0, AppStyle.dp(context, 12), 0, 0)
        })
    }

    /** Places text received from Android Share in the field for review. */
    fun showSharedText(value: String) {
        sharedText.setText(value)
    }

    fun draftText(): String = sharedText.text.toString()

    /** Lists items received from Android Share behind one explicit Send button. */
    fun offerSharedItems(shared: List<Uri>, sharedMime: String?) {
        transferRows.removeAllViews()
        transferRows.addView(TextView(context).apply {
            text = if (shared.size == 1) "1 item ready to send" else "${shared.size} items ready to send"
        })
        transferRows.addView(Button(context).apply {
            text = "Send shared items to PC"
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
        if (host.trustedStore.current() == null) {
            host.showStatus("Pair a desktop first, then share again")
            return
        }
        transferRows.removeAllViews()
        for (uri in uris.take(MAX_SHARED_ITEMS)) {
            val progress = TextView(context).apply { text = "Preparing shared item…" }
            val retry = Button(context).apply {
                text = "Retry transfer"
                visibility = View.GONE
            }
            transferRows.addView(progress)
            transferRows.addView(retry)
            host.runInBackground {
                try {
                    val mime = context.contentResolver.getType(uri) ?: sharedMime.orEmpty()
                    val purpose = if (mime.startsWith("image/") || mime.startsWith("video/"))
                        "photo" else "file"
                    val prepared = PairingClient().prepareDocument(context, uri, purpose)
                    host.activity.runOnUiThread {
                        progress.text = "${prepared.fileName}: waiting for PC approval"
                        retry.setOnClickListener {
                            retry.visibility = View.GONE
                            host.runInBackground { transfer(prepared, progress, retry) }
                        }
                    }
                    transfer(prepared, progress, retry)
                } catch (failure: Exception) {
                    host.activity.runOnUiThread {
                        progress.text = "Could not prepare share: ${failure.message ?: "read error"}"
                    }
                }
            }
        }
        host.showStatus(if (uris.size > MAX_SHARED_ITEMS) "Sending the first 20 shared items"
            else "Sending ${uris.size} shared item(s) to PC")
        AppStyle.styleTree(transferRows)
    }

    /** Runs on a background thread; reports progress at most four times a second. */
    private fun transfer(document: PairingClient.PreparedDocument, progress: TextView,
        retry: Button) {
        val desktop = host.trustedStore.current()
        if (desktop == null) {
            host.activity.runOnUiThread { progress.text = "Desktop is no longer paired" }
            return
        }
        try {
            var lastUpdate = 0L
            val savedName = PairingClient().sendDocument(context, desktop, document) { sent, total ->
                val now = SystemClock.elapsedRealtime()
                if (now - lastUpdate >= 250 || sent == total) {
                    lastUpdate = now
                    host.activity.runOnUiThread {
                        progress.text = "${document.fileName}: $sent / $total bytes"
                    }
                }
            }
            host.activity.runOnUiThread {
                progress.text = if (document.purpose == "photo")
                    "$savedName imported to desktop Pictures/LinkDeck"
                else "$savedName saved in the desktop inbox"
                retry.visibility = View.GONE
            }
        } catch (failure: Exception) {
            host.activity.runOnUiThread {
                progress.text = "${document.fileName}: ${failure.message ?: "transfer failed"}"
                retry.visibility = View.VISIBLE
            }
        }
    }

    companion object {
        const val MAX_TEXT_BYTES = 16384
        const val MAX_SHARED_ITEMS = 20
    }
}
