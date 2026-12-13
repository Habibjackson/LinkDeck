package org.linkdeck.app.ui

import android.content.ClipData
import android.content.ClipboardManager
import android.os.PersistableBundle
import android.os.SystemClock
import android.widget.Button
import org.linkdeck.app.pairing.PairingClient
import org.linkdeck.app.pairing.TrustedDesktop
import java.util.concurrent.atomic.AtomicReference
import kotlin.concurrent.thread

/** Only watches new plain-text copies while both peers have opted in. */
internal class ClipboardCard(private val host: ScreenHost) {
    private val activity = host.activity
    private val clipboard = activity.getSystemService(ClipboardManager::class.java)
    val view = AppStyle.card(activity, "Live clipboard")
    private val instructions = "Start sync in Text and links → Clipboard on your PC. New copies replace both clipboards for up to 5 minutes. Keep this screen open and avoid passwords or codes."
    private val status = AppStyle.label(activity, instructions)
    private val toggle = Button(activity)
    private var outgoing = AtomicReference<String?>()
    @Volatile private var worker: Thread? = null
    private val listener = ClipboardManager.OnPrimaryClipChangedListener {
        outgoing.set(null)
        if (worker == null || !view.isShown || !activity.hasWindowFocus())
            return@OnPrimaryClipChangedListener
        val clip = clipboard.primaryClip ?: return@OnPrimaryClipChangedListener
        if (clip.itemCount != 1 || clip.description.extras?.getBoolean(SENSITIVE) == true)
            return@OnPrimaryClipChangedListener
        val item = clip.getItemAt(0)
        if (item.uri != null || item.intent != null) return@OnPrimaryClipChangedListener
        val text = item.text?.toString() ?: return@OnPrimaryClipChangedListener
        if (text.isNotBlank() && text.toByteArray().size <= 16384) {
            outgoing.set(text)
            status.text = "New text copied on this phone. Leave this screen to stop."
        }
    }

    init {
        view.addView(status)
        view.addView(toggle.apply {
            text = "Start clipboard sync"
            setOnClickListener {
                if (worker != null) {
                    stop()
                    return@setOnClickListener
                }
                if (!host.localNetworkReady()) return@setOnClickListener
                val desktop = host.trustedStore.current()
                if (desktop == null) host.showStatus("Pair a PC before syncing")
                else start(desktop)
            }
        })
    }

    fun stop() {
        val running = worker ?: return
        worker = null
        clipboard.removePrimaryClipChangedListener(listener)
        outgoing.set(null)
        running.interrupt()
        status.text = instructions
        toggle.text = "Start clipboard sync"
    }

    private fun start(desktop: TrustedDesktop) {
        status.text = "Connecting to your PC…"
        toggle.text = "Stop clipboard sync"
        // A finishing worker must never consume a new session's pending copy.
        val pending = AtomicReference<String?>()
        outgoing = pending
        val deadline = SystemClock.elapsedRealtime() + 300000
        val job = thread(start = false, name = "LinkDeck clipboard") {
            val self = Thread.currentThread()
            try {
                val client = PairingClient()
                client.openSession(desktop).use { socket ->
                    if (worker !== self) return@use
                    client.exchangeClipboard(socket, null)
                    activity.runOnUiThread {
                        if (worker !== self) return@runOnUiThread
                        clipboard.addPrimaryClipChangedListener(listener)
                        status.text = "Syncing new text. Keep this screen open. Avoid passwords and codes."
                    }
                    while (worker === self && SystemClock.elapsedRealtime() < deadline) {
                        Thread.sleep(1000)
                        if (worker !== self || SystemClock.elapsedRealtime() >= deadline ||
                            host.trustedStore.current() != desktop) break
                        val text = client.exchangeClipboard(socket, pending.getAndSet(null))
                        if (text.isNotEmpty()) activity.runOnUiThread {
                            if (worker !== self || !view.isShown || !activity.hasWindowFocus() ||
                                pending.get() != null || SystemClock.elapsedRealtime() >= deadline)
                                return@runOnUiThread
                            val clip = ClipData.newPlainText("LinkDeck", text)
                            // Avoid system previews and skip our own change listener.
                            clip.description.extras = PersistableBundle().apply { putBoolean(SENSITIVE, true) }
                            clipboard.setPrimaryClip(clip)
                            status.text = "Copied from your PC. Leave this screen to stop."
                        }
                    }
                }
            } catch (_: Exception) {
                // Show only a generic message. Clipboard data must not enter error logs.
            } finally {
                activity.runOnUiThread {
                    if (worker === self) {
                        stop()
                        status.text = "Sync ended. Start sync on the PC first, then tap Start clipboard sync."
                    }
                }
            }
        }
        worker = job
        job.start()
    }

    private companion object {
        const val SENSITIVE = "android.content.extra.IS_SENSITIVE"
    }
}
