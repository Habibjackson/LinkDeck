package org.linkdeck.app.ui

import android.content.Intent
import android.os.Build
import android.view.inputmethod.EditorInfo
import android.view.View
import android.view.ViewGroup
import android.widget.Button
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.TextView
import org.linkdeck.app.connection.DesktopConnectionService
import org.linkdeck.app.discovery.DesktopDiscovery
import org.linkdeck.app.pairing.ManualPairingCode
import org.linkdeck.app.pairing.PairingClient
import org.linkdeck.app.pairing.PairingCode
import org.linkdeck.app.pairing.TrustedDesktop

/** Finds a desktop, pairs with it, and verifies or updates its address. */
internal class ConnectCard(private val host: ScreenHost, openScanner: () -> Unit,
    private val pairingComplete: () -> Unit) {
    private val context = host.activity
    val card: LinearLayout = AppStyle.card(context, "Connect to your PC")
    private var afterNetworkGrant: (() -> Unit)? = null
    private val pairedHint = AppStyle.label(context,
        "This phone is already paired. Approving a new PC replaces the saved connection.").apply {
        visibility = View.GONE
        setPadding(0, 0, 0, AppStyle.dp(context, 12))
    }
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
        hint = "24-character pairing code"
        imeOptions = EditorInfo.IME_ACTION_DONE or EditorInfo.IME_FLAG_NO_PERSONALIZED_LEARNING
        importantForAutofill = View.IMPORTANT_FOR_AUTOFILL_NO
        isSaveEnabled = false
        inputType = android.text.InputType.TYPE_CLASS_TEXT or
            android.text.InputType.TYPE_TEXT_FLAG_CAP_CHARACTERS or
            android.text.InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS
        setSingleLine(true)
    }
    private val codeForm = AppStyle.verticalList(context).apply {
        setPadding(0, AppStyle.dp(context, 12), 0, 0)
    }
    private val codeToggle: Button
    private val scan = Button(context).apply {
        text = "Scan QR code"
        tag = AppStyle.PRIMARY_ACTION_TAG
        setOnClickListener { withNetwork(openScanner) }
    }
    private val submit = Button(context).apply {
        text = "Pair with PC"
        tag = AppStyle.PRIMARY_ACTION_TAG
        setOnClickListener { withNetwork { pair(pairingText.text.toString()) } }
    }
    private val updateAddress = Button(context).apply {
        text = "Update saved PC address"
        setOnClickListener { updatePairedAddress(this) }
    }

    init {
        fun step(title: String, detail: String) {
            card.addView(AppStyle.label(context, title, 16f, AppStyle.text, medium = true).apply {
                isAccessibilityHeading = true
                setPadding(0, AppStyle.dp(context, 10), 0, AppStyle.dp(context, 3))
            })
            card.addView(AppStyle.label(context, detail).apply {
                setPadding(0, 0, 0, AppStyle.dp(context, 10))
            })
        }
        card.addView(pairedHint)
        step("1   Prepare", "Connect both devices to the same Wi-Fi. Open LinkDeck on the PC and choose Show QR code.")
        step("2   Connect", "Scan the code using this app or enter it without camera access.")
        card.addView(scan)
        pairingText.setOnEditorActionListener { _, action, _ ->
            if (action == EditorInfo.IME_ACTION_DONE && submit.isEnabled) submit.performClick() else false
        }
        codeForm.addView(pairingText, ViewGroup.LayoutParams.MATCH_PARENT,
            ViewGroup.LayoutParams.WRAP_CONTENT)
        codeForm.addView(submit)
        codeToggle = AppStyle.disclosure(card, "Enter pairing code", "Hide pairing code", codeForm) {
            pairingText.requestFocus()
        }
        step("3   Approve", "Check the phone name on your PC, then choose Approve. Codes expire after two minutes.")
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

    private fun withNetwork(action: () -> Unit) {
        if (host.localNetworkReady()) action() else afterNetworkGrant = action
    }

    fun completePermissionRequest(granted: Boolean): Boolean {
        val resume = afterNetworkGrant ?: return false
        afterNetworkGrant = null
        if (!granted || !card.isShown) return false
        resume()
        return true
    }

    fun showManualEntry() {
        if (codeForm.visibility != View.VISIBLE) codeToggle.performClick()
        pairingText.requestFocus()
    }

    /** Fills in an invitation that arrived through a linkdeck:// link. */
    fun showInvitation(text: String) {
        showManualEntry()
        pairingText.setText(text)
    }

    fun acceptScan(text: String) {
        pair(text, fromScanner = true)
    }

    fun stopDiscovery() {
        afterNetworkGrant = null
        discovery.stop()
        candidates.visibility = View.GONE
    }

    fun update(isPaired: Boolean) {
        pairedHint.visibility = if (isPaired) View.VISIBLE else View.GONE
        updateAddress.visibility = pairedHint.visibility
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

    private fun pair(text: String, fromScanner: Boolean = false) {
        if (!scan.isEnabled || !host.localNetworkReady()) return
        val override = manualHost.text.toString().trim().ifEmpty { null }
        if (override != null && !PairingCode.validHost(override)) {
            host.showStatus("Enter a valid PC address or leave the address blank")
            return
        }
        val input = text.trim()
        val isInvitation = fromScanner || input.startsWith("linkdeck://") || input.startsWith('{')
        if (isInvitation) {
            val invitation = try {
                val parsed = PairingCode.parse(input)
                override?.let { parsed.withHost(it) } ?: parsed
            } catch (_: Exception) {
                host.showStatus("Invalid or expired invitation. Create a new one on your PC.")
                return
            }
            enroll { client, wait ->
                client.enroll(invitation, Build.MODEL, alternateAddresses = {
                    if (override != null) emptyList() else discover().map { (address, port) ->
                        invitation.copy(host = address, port = port)
                    }
                }, onWaitingApproval = wait)
            }
        } else {
            val code = try {
                ManualPairingCode.parse(input)
            } catch (_: IllegalArgumentException) {
                pairingText.error = "Enter all 24 characters from the PC. Spaces and dashes are optional."
                pairingText.requestFocus()
                return
            }
            enroll { client, wait ->
                val addresses = if (override == null) discover() else listOf(override to 24801)
                client.enrollManual(code, Build.MODEL, addresses, wait)
            }
        }
    }

    private fun discover(): List<Pair<String, Int>> {
        host.activity.runOnUiThread { host.showStatus("Looking for your PC on the local network…") }
        return DesktopDiscovery.findNearby(context).map { candidate -> candidate.host to candidate.port }
    }

    private fun enroll(action: (PairingClient, () -> Unit) -> TrustedDesktop) {
        scan.isEnabled = false
        submit.isEnabled = false
        host.showStatus("Connecting securely to your PC…")
        host.runInBackground {
            try {
                val trusted = action(PairingClient()) {
                    host.activity.runOnUiThread { host.showStatus("Approve this phone in LinkDeck on your PC") }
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
                host.activity.runOnUiThread {
                    val reason = when {
                        PairingClient.isIdentityMismatch(failure) ->
                            "Desktop identity differs from the invitation. Scan a fresh invitation from your desktop."
                        failure is java.io.EOFException ->
                            "The desktop closed the pairing connection. Create a new invitation and try again."
                        else -> "Couldn’t pair. Check that both devices are on the same Wi-Fi, then choose New code on your PC."
                    }
                    host.showStatus(reason)
                }
            } finally {
                host.activity.runOnUiThread {
                    scan.isEnabled = true
                    submit.isEnabled = true
                }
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
