package org.linkdeck.app.ui

import android.app.AlertDialog
import android.content.Intent
import android.view.View
import android.widget.Button
import android.widget.LinearLayout
import android.widget.Switch
import android.widget.TextView
import org.linkdeck.app.connection.DesktopConnectionService
import org.linkdeck.app.pairing.DownloadQueue
import org.linkdeck.app.pairing.UploadJournal
import org.linkdeck.app.pairing.PhoneMediaLibrary
import org.linkdeck.app.pairing.PhonePeople
import org.linkdeck.app.pairing.SelectedMediaCatalog

internal class ConnectionSettingsCard(private val host: ScreenHost, openPairing: () -> Unit,
    checkConnection: () -> Unit, private val connectionChanged: () -> Unit) {
    private val context = host.activity
    val card: LinearLayout = AppStyle.card(context, "Paired PC")
    private val address = TextView(context)
    private val pairedActions = AppStyle.verticalList(context)
    private val forgetButton: Button
    private val keepConnected = Switch(context).apply {
        text = "Keep connected"
        setOnClickListener { setBackgroundConnection(isChecked) }
    }
    private val pair = Button(context).apply {
        tag = AppStyle.PRIMARY_ACTION_TAG
        setOnClickListener { openPairing() }
    }

    init {
        card.addView(address)
        pairedActions.addView(keepConnected)
        pairedActions.addView(Button(context).apply {
            text = "Check connection"
            setOnClickListener { checkConnection() }
        })
        forgetButton = Button(context).apply {
            text = "Forget this PC"
            tag = AppStyle.DANGER_ACTION_TAG
            setOnClickListener {
                AlertDialog.Builder(context)
                    .setTitle("Forget this PC?")
                    .setMessage("To connect again, pair this phone with the PC using a new invitation.")
                    .setNegativeButton("Cancel", null)
                    .setPositiveButton("Forget") { _, _ -> forgetDesktop() }
                    .show()
            }
        }
        card.addView(pairedActions)
        card.addView(pair)
        card.addView(forgetButton)
    }

    fun update() {
        val desktop = host.trustedStore.current()
        address.text = desktop?.host ?: "No PC paired"
        pairedActions.visibility = if (desktop == null) View.GONE else View.VISIBLE
        forgetButton.visibility = pairedActions.visibility
        keepConnected.isChecked = desktop != null && host.trustedStore.autoConnectEnabled()
        pair.text = if (desktop == null) "Pair a PC" else "Pair again or change address"
        pair.tag = if (desktop == null) AppStyle.PRIMARY_ACTION_TAG else AppStyle.INLINE_ACTION_TAG
        AppStyle.styleTree(pair)
    }

    private fun setBackgroundConnection(enabled: Boolean) {
        if (enabled && !host.localNetworkReady()) {
            update()
            return
        }
        val previous = host.trustedStore.autoConnectEnabled()
        try {
            host.trustedStore.setAutoConnectEnabled(enabled)
            if (enabled) host.startBackgroundConnection()
            else stopConnectionService()
            host.showStatus(if (enabled) "Background connection enabled" else "Background connection stopped")
        } catch (failure: RuntimeException) {
            runCatching { host.trustedStore.setAutoConnectEnabled(previous) }
            host.showStatus("Could not change background connection settings")
        } finally {
            connectionChanged()
        }
    }

    private fun forgetDesktop() {
        try {
            SelectedMediaCatalog(context).clearLocalAccess()
            PhoneMediaLibrary(context).enabled = false
            PhonePeople(context).apply {
                contactsEnabled = false
                callsEnabled = false
            }
            host.trustedStore.clear()
            DownloadQueue.get(context).forgetDesktop()
            UploadJournal(context).clear()
            stopConnectionService()
            host.showStatus("Desktop forgotten on this phone")
        } catch (failure: Exception) {
            host.showStatus("Could not forget desktop: ${failure.message ?: "storage error"}")
        } finally {
            connectionChanged()
            host.refreshPhoneDataControls()
        }
    }

    private fun stopConnectionService() {
        context.stopService(Intent(context, DesktopConnectionService::class.java))
    }
}
