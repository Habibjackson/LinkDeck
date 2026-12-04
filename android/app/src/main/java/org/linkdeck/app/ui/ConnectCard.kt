package org.linkdeck.app.ui

import android.content.Intent
import android.os.Build
import android.util.Log
import android.view.View
import android.view.ViewGroup
import android.widget.Button
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.TextView
import org.linkdeck.app.connection.DesktopConnectionService
import org.linkdeck.app.discovery.DesktopDiscovery
import org.linkdeck.app.pairing.PairingClient
import org.linkdeck.app.pairing.PairingCode

/** Finds a desktop, pairs with it, and verifies or updates its address. */
internal class ConnectCard(private val host: ScreenHost, private val pairingComplete: () -> Unit) {
    private val context = host.activity
    val card: LinearLayout = AppStyle.card(context, "Pairing invitation")
    private val candidates = TextView(context).apply { visibility = View.GONE }
    private val discovery = DesktopDiscovery(context) { found ->
        host.activity.runOnUiThread {
            candidates.text = if (found.isEmpty()) "No desktop discovered"
                else found.joinToString("\n") { "${it.name} · ${it.host}:${it.port}" }
        }
    }
    private val manualHost = EditText(context).apply {
        hint = "Optional PC address"
        inputType = android.text.InputType.TYPE_CLASS_TEXT or
            android.text.InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS
        setSingleLine(true)
    }
    private val pairingText = EditText(context).apply {
        hint = "Paste invitation"
        inputType = android.text.InputType.TYPE_CLASS_TEXT or
            android.text.InputType.TYPE_TEXT_FLAG_MULTI_LINE or
            android.text.InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS
        minLines = 2
        maxLines = 4
    }
    private val updateAddress = Button(context).apply {
        text = "Update saved PC address"
        setOnClickListener { updatePairedAddress(this) }
    }

    init {
        card.addView(TextView(context).apply {
            text = "In LinkDeck on your PC, choose Pair a phone. Scan the QR code with your camera or paste the invitation below."
            setPadding(0, 0, 0, AppStyle.dp(context, 12))
        })
        card.addView(pairingText, ViewGroup.LayoutParams.MATCH_PARENT,
            ViewGroup.LayoutParams.WRAP_CONTENT)
        card.addView(Button(context).apply {
            text = "Pair with PC"
            tag = AppStyle.PRIMARY_ACTION_TAG
            setOnClickListener { pair(this) }
        })
        val advanced = AppStyle.verticalList(context).apply {
            setPadding(0, AppStyle.dp(context, 12), 0, 0)
            addView(manualHost, ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT)
            addView(updateAddress)
            addView(Button(context).apply {
                text = "Find nearby PCs"
                setOnClickListener {
                    if (!host.localNetworkReady()) return@setOnClickListener
                    try {
                        discovery.start()
                        candidates.visibility = View.VISIBLE
                        host.showStatus("Searching the local network")
                    } catch (_: RuntimeException) {
                        host.showStatus("Could not start discovery. Enter your PC’s address to connect.")
                    }
                }
            })
            addView(candidates)
        }
        AppStyle.disclosure(card, "Advanced connection options", "Hide connection options", advanced)
    }

    /** Fills in an invitation that arrived through a linkdeck:// link. */
    fun showInvitation(text: String) {
        pairingText.setText(text)
    }

    fun stopDiscovery() {
        discovery.stop()
        candidates.visibility = View.GONE
    }

    fun update(isPaired: Boolean) {
        updateAddress.visibility = if (isPaired) View.VISIBLE else View.GONE
    }

    private fun updatePairedAddress(button: Button) {
        if (!host.localNetworkReady()) return
        val trusted = host.trustedStore.current()
        if (trusted == null) {
            host.showStatus("Pair a desktop first")
            return
        }
        val address = manualHost.text.toString().trim()
        if (!PairingCode.validHost(address)) {
            host.showStatus("Enter a valid desktop address first")
            return
        }
        button.isEnabled = false
        host.showStatus("Verifying paired desktop at new address…")
        host.runInBackground {
            var saved = false
            try {
                // The saved certificate pin must match at the new address.
                PairingClient().checkConnection(trusted.copy(host = address))
                check(host.trustedStore.updateEndpoint(trusted, address, trusted.port)) {
                    "Paired desktop changed during verification"
                }
                saved = true
                host.activity.runOnUiThread {
                    try {
                        if (host.trustedStore.autoConnectEnabled()) {
                            context.startForegroundService(Intent(context,
                                DesktopConnectionService::class.java)
                                .setAction(DesktopConnectionService.ACTION_RECONNECT))
                            host.showStatus("Verified desktop address updated")
                        } else {
                            host.showStatus("Verified address saved; connect when ready")
                        }
                    } catch (failure: RuntimeException) {
                        host.showStatus("Address saved, but background connection could not start")
                    } finally {
                        button.isEnabled = true
                    }
                }
            } catch (failure: Exception) {
                host.activity.runOnUiThread {
                    host.showStatus(if (saved) "Address saved, but automatic reconnect failed"
                        else "Address not saved: ${failure.message ?: "verification failed"}")
                    button.isEnabled = true
                }
            }
        }
    }

    private fun pair(button: Button) {
        if (!host.localNetworkReady()) return
        val override = manualHost.text.toString().trim().ifEmpty { null }
        if (override != null && !PairingCode.validHost(override)) {
            host.showStatus("Enter a valid PC address or leave the address blank")
            return
        }
        val invitation = try {
            val parsed = PairingCode.parse(pairingText.text.toString())
            override?.let { parsed.withHost(it) } ?: parsed
        } catch (_: Exception) {
            host.showStatus("Invalid or expired pairing invitation. Create a new one on the desktop.")
            return
        }
        button.isEnabled = false
        host.showStatus("Connecting securely to desktop…")
        host.runInBackground {
            try {
                val trusted = PairingClient().enroll(invitation, Build.MODEL, alternateAddresses = {
                    if (override != null) emptyList() else {
                        host.activity.runOnUiThread { host.showStatus("Looking for the desktop on Wi-Fi…") }
                        DesktopDiscovery.findNearby(context).map { candidate ->
                            invitation.copy(host = candidate.host, port = candidate.port)
                        }
                    }
                }) {
                    host.activity.runOnUiThread {
                        host.showStatus("Check the desktop and approve this phone")
                    }
                }
                host.trustedStore.save(trusted)
                host.activity.runOnUiThread {
                    pairingText.text.clear()
                    manualHost.text.clear()
                    pairingComplete()
                    try {
                        host.startBackgroundConnection(reconnect = true)
                        host.showStatus("Paired and authenticated with desktop")
                    } catch (_: RuntimeException) {
                        host.showStatus("Paired with desktop. Tap Keep connected to start the background connection.")
                    }
                }
            } catch (failure: Exception) {
                Log.e("LinkDeckPairing", "Enrollment failed", failure)
                host.activity.runOnUiThread {
                    val reason = when {
                        PairingClient.isIdentityMismatch(failure) ->
                            "Desktop identity differs from the invitation. Scan a fresh invitation from your desktop."
                        failure is java.io.EOFException ->
                            "The desktop closed the pairing connection. Create a new invitation and try again."
                        else -> "Pairing failed: ${failure.message ?: "connection error"}"
                    }
                    host.showStatus(reason)
                }
            } finally {
                host.activity.runOnUiThread { button.isEnabled = true }
            }
        }
    }

    fun checkConnection() {
        if (!host.localNetworkReady()) return
        val trusted = host.trustedStore.current()
        if (trusted == null) {
            host.showStatus("Pair a desktop first")
            return
        }
        host.showStatus("Checking desktop identity…")
        host.runInBackground {
            try {
                PairingClient().checkConnection(trusted)
                host.activity.runOnUiThread { host.showStatus("Desktop authenticated and available") }
            } catch (failure: Exception) {
                val reason = if (PairingClient.isIdentityMismatch(failure))
                    PairingClient.IDENTITY_CHANGED_MESSAGE
                    else "Connection failed: ${failure.message ?: "network error"}"
                host.activity.runOnUiThread { host.showStatus(reason) }
            }
        }
    }
}
