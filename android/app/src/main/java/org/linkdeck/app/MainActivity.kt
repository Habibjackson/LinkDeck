package org.linkdeck.app

import android.Manifest
import android.app.Activity
import android.app.NotificationManager
import android.content.ComponentName
import android.content.ClipData
import android.content.ClipboardManager
import android.content.Intent
import android.content.pm.PackageManager
import android.graphics.Color
import android.graphics.Typeface
import android.graphics.drawable.GradientDrawable
import android.os.Build
import android.os.Bundle
import android.os.SystemClock
import android.provider.Settings
import android.util.Log
import android.view.ViewGroup
import android.view.Gravity
import android.widget.Button
import android.widget.CheckBox
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import android.view.View
import android.net.Uri
import android.text.InputFilter
import org.linkdeck.app.discovery.DesktopDiscovery
import org.linkdeck.app.connection.DesktopConnectionService
import org.linkdeck.app.connection.PhoneWallpaper
import org.linkdeck.app.pairing.PairingCode
import org.linkdeck.app.pairing.PairingClient
import org.linkdeck.app.pairing.PhoneMediaLibrary
import org.linkdeck.app.pairing.PhonePeople
import org.linkdeck.app.pairing.SelectedMediaCatalog
import org.linkdeck.app.pairing.PhoneSaveDestination
import org.linkdeck.app.pairing.TrustedDesktopStore
import org.linkdeck.app.notifications.LinkDeckNotificationListener
import org.linkdeck.app.notifications.NotificationPreferences
import java.util.concurrent.Executors

class MainActivity : Activity() {
    private lateinit var status: TextView
    private lateinit var scroll: ScrollView
    private lateinit var shareCard: LinearLayout
    private lateinit var connectCard: LinearLayout
    private lateinit var candidates: TextView
    private lateinit var discovery: DesktopDiscovery
    private lateinit var trustedStore: TrustedDesktopStore
    private lateinit var pairingText: EditText
    private lateinit var sharedText: EditText
    private lateinit var notificationAccessStatus: TextView
    private lateinit var notificationApps: LinearLayout
    private lateinit var forwardingToggle: CheckBox
    private lateinit var transferRows: LinearLayout
    private lateinit var photoAccessStatus: TextView
    private lateinit var contactsAccessStatus: TextView
    private lateinit var callsAccessStatus: TextView
    private lateinit var photoAllowButton: Button
    private lateinit var contactsAllowButton: Button
    private lateinit var callsAllowButton: Button
    private lateinit var photoSettingsButton: Button
    private lateinit var photoStopButton: Button
    private lateinit var contactsStopButton: Button
    private lateinit var callsStopButton: Button
    private lateinit var desktopFiles: LinearLayout
    private lateinit var saveFolderStatus: TextView
    private lateinit var wallpaperStatus: TextView
    private lateinit var incomingShares: LinearLayout
    private var manualAddress: String? = null
    private val worker = Executors.newFixedThreadPool(2)

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val screen = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(18), dp(20), dp(18), dp(28))
            setBackgroundColor(Color.rgb(15, 28, 34))
        }
        var column = addCard(screen)
        scroll = ScrollView(this).apply {
            isFillViewport = true
            addView(screen)
        }
        setContentView(scroll)
        window.statusBarColor = Color.rgb(15, 28, 34)
        window.navigationBarColor = Color.rgb(15, 28, 34)
        window.decorView.systemUiVisibility = window.decorView.systemUiVisibility and
            View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR.inv() and
            View.SYSTEM_UI_FLAG_LIGHT_NAVIGATION_BAR.inv()
        trustedStore = TrustedDesktopStore(this)

        column.addView(TextView(this).apply {
            text = "LinkDeck"
            textSize = 28f
        })
        column.addView(TextView(this).apply {
            text = "Your phone, nearby"
        })
        status = TextView(this).apply {
            text = if (trustedStore.current() == null) "No desktop is paired"
                else "Paired with your PC"
        }
        column.addView(status)
        candidates = TextView(this).apply {
            text = "No desktop discovered"
            visibility = if (trustedStore.current() == null) View.VISIBLE else View.GONE
        }
        column.addView(candidates)

        connectCard = addCard(screen, "Connect to PC")
        column = connectCard

        discovery = DesktopDiscovery(this) { found ->
            runOnUiThread {
                candidates.text = if (found.isEmpty()) "No desktop discovered"
                    else found.joinToString("\n") { "${it.name} · ${it.host}:${it.port}" }
            }
        }
        column.addView(Button(this).apply {
            text = "Find nearby desktops"
            setOnClickListener {
                if (localNetworkReady()) {
                    candidates.visibility = View.VISIBLE
                    discovery.start()
                    status.text = "Searching the local network"
                }
            }
        })

        val manualHost = EditText(this).apply {
            hint = "Desktop address when discovery is blocked"
            inputType = android.text.InputType.TYPE_CLASS_TEXT
        }
        column.addView(manualHost, ViewGroup.LayoutParams.MATCH_PARENT,
            ViewGroup.LayoutParams.WRAP_CONTENT)
        column.addView(Button(this).apply {
            text = "Use manual address"
            setOnClickListener {
                val host = manualHost.text.toString().trim()
                if (host.isEmpty()) {
                    manualAddress = null
                    status.text = "Using the address in the invitation"
                } else if (PairingCode.validHost(host)) {
                    manualAddress = host
                    status.text = "Using manual address $host for pairing"
                } else {
                    status.text = "Invalid desktop address"
                }
            }
        })
        column.addView(Button(this).apply {
            text = "Update paired desktop address"
            setOnClickListener {
                if (!localNetworkReady()) return@setOnClickListener
                val trusted = trustedStore.current()
                if (trusted == null) {
                    status.text = "Pair a desktop first"
                    return@setOnClickListener
                }
                val host = manualHost.text.toString().trim()
                if (!PairingCode.validHost(host)) {
                    status.text = "Enter a valid desktop address first"
                    return@setOnClickListener
                }
                isEnabled = false
                status.text = "Verifying paired desktop at new address…"
                worker.execute {
                    var saved = false
                    try {
                        PairingClient().checkConnection(trusted.copy(host = host))
                        check(trustedStore.updateEndpoint(trusted, host, trusted.port)) {
                            "Paired desktop changed during verification"
                        }
                        saved = true
                        runOnUiThread {
                            try {
                                if (trustedStore.autoConnectEnabled()) {
                                    startForegroundService(Intent(this@MainActivity,
                                        DesktopConnectionService::class.java)
                                        .setAction(DesktopConnectionService.ACTION_RECONNECT))
                                    status.text = "Verified desktop address updated"
                                } else {
                                    status.text = "Verified address saved; connect when ready"
                                }
                            } catch (failure: RuntimeException) {
                                status.text = "Address saved, but background connection could not start"
                            } finally {
                                isEnabled = true
                            }
                        }
                    } catch (failure: Exception) {
                        runOnUiThread {
                            status.text = if (saved) "Address saved, but automatic reconnect failed"
                                else "Address not saved: ${failure.message ?: "verification failed"}"
                            isEnabled = true
                        }
                    }
                }
            }
        })

        pairingText = EditText(this).apply {
            hint = "Pairing QR text"
            minLines = 2
        }
        column.addView(pairingText, ViewGroup.LayoutParams.MATCH_PARENT,
            ViewGroup.LayoutParams.WRAP_CONTENT)
        column.addView(Button(this).apply {
            text = "Pair with desktop"
            setOnClickListener {
                if (!localNetworkReady()) return@setOnClickListener
                val override = manualAddress
                val invitation = try {
                    val parsed = PairingCode.parse(pairingText.text.toString())
                    override?.let { parsed.withHost(it) } ?: parsed
                } catch (_: Exception) {
                    status.text = "Invalid or expired pairing invitation. Create a new one on the desktop."
                    return@setOnClickListener
                }
                isEnabled = false
                status.text = "Connecting securely to desktop…"
                worker.execute {
                    try {
                        val trusted = PairingClient().enroll(invitation, Build.MODEL, alternateAddresses = {
                            if (override != null) emptyList() else {
                                runOnUiThread { status.text = "Looking for the desktop on Wi-Fi…" }
                                DesktopDiscovery.findNearby(this@MainActivity).map { candidate ->
                                    invitation.copy(host = candidate.host, port = candidate.port)
                                }
                            }
                        }) {
                            runOnUiThread {
                                status.text = "Check the desktop and approve this phone"
                            }
                        }
                        trustedStore.save(trusted)
                        runOnUiThread {
                            pairingText.text.clear()
                            candidates.visibility = View.GONE
                            try {
                                startBackgroundConnection(reconnect = true)
                                status.text = "Paired and authenticated with desktop"
                            } catch (_: RuntimeException) {
                                status.text = "Paired with desktop. Tap Keep connected to start the background connection."
                            }
                        }
                    } catch (failure: Exception) {
                        Log.e("LinkDeckPairing", "Enrollment failed", failure)
                        runOnUiThread {
                            val reason = when {
                                PairingClient.isIdentityMismatch(failure) ->
                                    "Desktop identity differs from the invitation. Scan a fresh invitation from your desktop."
                                failure is java.io.EOFException ->
                                    "The desktop closed the pairing connection. Create a new invitation and try again."
                                else -> "Pairing failed: ${failure.message ?: "connection error"}"
                            }
                            status.text = reason
                        }
                    } finally {
                        runOnUiThread { isEnabled = true }
                    }
                }
            }
        })
        column.addView(Button(this).apply {
            text = "Check connection"
            setOnClickListener {
                if (!localNetworkReady()) return@setOnClickListener
                val trusted = trustedStore.current()
                if (trusted == null) {
                    status.text = "Pair a desktop first"
                    return@setOnClickListener
                }
                status.text = "Checking desktop identity…"
                worker.execute {
                    try {
                        PairingClient().checkConnection(trusted)
                        runOnUiThread { status.text = "Desktop authenticated and available" }
                    } catch (failure: Exception) {
                        runOnUiThread {
                            status.text = "Connection failed: ${failure.message ?: "network error"}"
                        }
                    }
                }
            }
        })
        column = addCard(screen, "Connection settings")
        column.addView(Button(this).apply {
            text = "Keep connected in background"
            setOnClickListener {
                if (!localNetworkReady()) return@setOnClickListener
                if (trustedStore.current() == null) {
                    status.text = "Pair a desktop first"
                    return@setOnClickListener
                }
                trustedStore.setAutoConnectEnabled(true)
                startBackgroundConnection()
                status.text = "Background connection enabled"
            }
        })
        column.addView(Button(this).apply {
            text = "Disconnect background service"
            setOnClickListener {
                trustedStore.setAutoConnectEnabled(false)
                startService(Intent(this@MainActivity, DesktopConnectionService::class.java)
                    .setAction(DesktopConnectionService.ACTION_STOP))
                status.text = "Background connection stopped for this device"
            }
        })
        column.addView(Button(this).apply {
            text = "Forget desktop"
            setOnClickListener {
                try {
                    SelectedMediaCatalog(this@MainActivity).clearLocalAccess()
                    PhoneMediaLibrary(this@MainActivity).enabled = false
                    PhonePeople(this@MainActivity).apply {
                        contactsEnabled = false
                        callsEnabled = false
                    }
                    trustedStore.clear()
                    startService(Intent(this@MainActivity, DesktopConnectionService::class.java)
                        .setAction(DesktopConnectionService.ACTION_STOP))
                    status.text = "Desktop forgotten on this phone"
                    candidates.visibility = View.VISIBLE
                    updatePhoneDataControls()
                } catch (failure: Exception) {
                    status.text = "Could not forget desktop: ${failure.message ?: "storage error"}"
                }
            }
        })
        column = addCard(screen, "Phone controls")
        column.addView(TextView(this).apply {
            text = "Your paired PC can change the sound profile, control media and ring this phone. Do Not Disturb needs Android access; media controls use notification access."
        })
        column.addView(Button(this).apply {
            text = "Allow Do Not Disturb access"
            setOnClickListener { startActivity(Intent(Settings.ACTION_NOTIFICATION_POLICY_ACCESS_SETTINGS)) }
        })
        column.addView(Button(this).apply {
            text = "Stop ringing"
            setOnClickListener {
                startService(Intent(this@MainActivity, DesktopConnectionService::class.java)
                    .setAction(DesktopConnectionService.ACTION_STOP_RING))
            }
        })
        column = addCard(screen, "Phone wallpaper")
        column.addView(TextView(this).apply {
            text = "Show your actual wallpaper in the PC's phone preview. On Android 13 and later, Android requires All files access to read wallpaper. LinkDeck uses that access only for this preview; photo sharing still follows your photo permissions."
        })
        wallpaperStatus = TextView(this)
        column.addView(wallpaperStatus)
        column.addView(CheckBox(this).apply {
            text = "Sync wallpaper to my paired PC"
            isChecked = PhoneWallpaper(this@MainActivity).enabled
            setOnCheckedChangeListener { _, checked ->
                PhoneWallpaper(this@MainActivity).enabled = checked
                updateWallpaperStatus()
            }
        })
        column.addView(Button(this).apply {
            text = "Allow wallpaper access"
            setOnClickListener {
                if (Build.VERSION.SDK_INT >= 33) {
                    startActivity(Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION,
                        Uri.parse("package:$packageName")))
                } else requestPermissions(arrayOf(Manifest.permission.READ_EXTERNAL_STORAGE), REQUEST_WALLPAPER_PERMISSION)
            }
        })
        column = addCard(screen, "Notifications")
        column.addView(TextView(this).apply {
            text = "Notification forwarding"
            textSize = 18f
        })
        notificationAccessStatus = TextView(this)
        column.addView(notificationAccessStatus)
        column.addView(Button(this).apply {
            text = "Open notification access settings"
            setOnClickListener {
                startActivity(Intent(Settings.ACTION_NOTIFICATION_LISTENER_SETTINGS))
            }
        })
        forwardingToggle = CheckBox(this).apply {
            text = "Forward selected app notifications"
            isChecked = NotificationPreferences(this@MainActivity).enabled
            setOnCheckedChangeListener { _, checked ->
                if (checked && !hasNotificationAccess()) {
                    isChecked = false
                    status.text = "Grant notification access in Android settings first"
                } else {
                    NotificationPreferences(this@MainActivity).enabled = checked
                    status.text = if (checked) "Selected apps can forward notifications"
                        else "Notification forwarding is off"
                }
            }
        }
        column.addView(forwardingToggle)
        column.addView(TextView(this).apply {
            text = "Select apps below. No app is selected by default."
        })
        notificationApps = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        column.addView(notificationApps)
        column.addView(Button(this).apply {
            text = "Refresh notification app list"
            setOnClickListener { renderNotificationApps() }
        })
        shareCard = addCard(screen, "Share to PC")
        column = shareCard
        transferRows = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        column.addView(transferRows)
        column.addView(TextView(this).apply { text = "Share text or a link"; textSize = 18f })
        sharedText = EditText(this).apply {
            hint = "Text or https:// link"
            minLines = 2
            filters = arrayOf(InputFilter.LengthFilter(16384))
        }
        column.addView(sharedText, ViewGroup.LayoutParams.MATCH_PARENT,
            ViewGroup.LayoutParams.WRAP_CONTENT)
        column.addView(Button(this).apply {
            text = "Send to desktop"
            setOnClickListener {
                if (!localNetworkReady()) return@setOnClickListener
                val desktop = trustedStore.current()
                val value = sharedText.text.toString().trim()
                if (desktop == null || value.isEmpty() || value.toByteArray().size > 16384) {
                    status.text = "Pair a desktop and enter up to 16 KiB of text"
                    return@setOnClickListener
                }
                val kind = if (Regex("^https?://\\S+$", RegexOption.IGNORE_CASE).matches(value))
                    "url" else "text"
                status.text = "Sending shared content securely…"
                worker.execute {
                    try {
                        PairingClient().shareText(desktop, value, kind)
                        runOnUiThread { status.text = "Shared content saved on desktop" }
                    } catch (failure: Exception) {
                        runOnUiThread {
                            status.text = "Sharing failed: ${failure.message ?: "connection error"}"
                        }
                    }
                }
            }
        })
        column.addView(TextView(this).apply {
            text = "Shared from desktop"
            textSize = 18f
        })
        column.addView(Button(this).apply {
            text = "Check shares from desktop"
            setOnClickListener {
                if (!localNetworkReady()) return@setOnClickListener
                val desktop = trustedStore.current()
                if (desktop == null) {
                    status.text = "Pair a desktop first"
                    return@setOnClickListener
                }
                status.text = "Checking desktop shares…"
                worker.execute {
                    try {
                        val items = PairingClient().fetchDesktopShares(desktop)
                        runOnUiThread { showDesktopShares(desktop, items) }
                    } catch (failure: Exception) {
                        runOnUiThread {
                            status.text = "Cannot fetch desktop shares: ${failure.message ?: "network error"}"
                        }
                    }
                }
            }
        })
        incomingShares = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        column.addView(incomingShares)
        column.addView(TextView(this).apply {
            text = "For files, photos, and links, tap Share in any Android app and choose Send to PC."
        })
        val photosCard = addCard(screen, "Photos on PC")
        column = photosCard
        column.addView(TextView(this).apply {
            text = "Choose all or selected photos in Android's permission prompt. Your PC shows previews; originals stay on your phone."
        })
        photoAccessStatus = TextView(this)
        photoStopButton = Button(this).apply {
            text = "Turn off"
            contentDescription = "Stop showing photos on PC"
            tag = INLINE_ACTION_TAG
            setOnClickListener {
                PhoneMediaLibrary(this@MainActivity).enabled = false
                updatePhoneDataControls()
                status.text = "Photo sharing stopped; PC updates when connected"
                requestPhoneDataSync()
            }
        }
        column.addView(accessRow(photoAccessStatus, photoStopButton))
        photoAllowButton = Button(this).apply {
            text = "Allow photos on PC"
            setOnClickListener {
                if (trustedStore.current() == null) {
                    status.text = "Pair a desktop first"
                    return@setOnClickListener
                }
                val permissions = if (Build.VERSION.SDK_INT >= 34) arrayOf(
                    Manifest.permission.READ_MEDIA_IMAGES,
                    Manifest.permission.READ_MEDIA_VIDEO,
                    Manifest.permission.READ_MEDIA_VISUAL_USER_SELECTED,
                ) else if (Build.VERSION.SDK_INT >= 33) arrayOf(
                    Manifest.permission.READ_MEDIA_IMAGES,
                    Manifest.permission.READ_MEDIA_VIDEO,
                ) else arrayOf(Manifest.permission.READ_EXTERNAL_STORAGE)
                requestPermissions(permissions, REQUEST_MEDIA_PERMISSION)
            }
        }
        column.addView(photoAllowButton)
        photoSettingsButton = Button(this).apply {
            text = "Change photo access in Android settings"
            setOnClickListener { openAppPermissionSettings() }
        }
        column.addView(photoSettingsButton)

        val peopleCard = addCard(screen, "Contacts and recent calls")
        column = peopleCard
        column.addView(TextView(this).apply {
            text = "Let your PC show your contacts and recent calls. Android asks for each permission separately."
        })
        contactsAccessStatus = TextView(this)
        contactsStopButton = Button(this).apply {
            text = "Turn off"
            contentDescription = "Stop sharing contacts with PC"
            tag = INLINE_ACTION_TAG
            setOnClickListener {
                PhonePeople(this@MainActivity).contactsEnabled = false
                updatePhoneDataControls()
                status.text = "Contact sharing stopped; PC updates when connected"
                requestPhoneDataSync()
            }
        }
        column.addView(accessRow(contactsAccessStatus, contactsStopButton))
        contactsAllowButton = Button(this).apply {
            text = "Allow contacts on PC"
            setOnClickListener {
                if (trustedStore.current() == null) {
                    status.text = "Pair a desktop first"
                    return@setOnClickListener
                }
                requestPermissions(arrayOf(Manifest.permission.READ_CONTACTS),
                    REQUEST_CONTACTS_PERMISSION)
            }
        }
        column.addView(contactsAllowButton)
        callsAccessStatus = TextView(this)
        callsStopButton = Button(this).apply {
            text = "Turn off"
            contentDescription = "Stop sharing recent calls with PC"
            tag = INLINE_ACTION_TAG
            setOnClickListener {
                PhonePeople(this@MainActivity).callsEnabled = false
                updatePhoneDataControls()
                status.text = "Recent call sharing stopped; PC updates when connected"
                requestPhoneDataSync()
            }
        }
        column.addView(accessRow(callsAccessStatus, callsStopButton))
        callsAllowButton = Button(this).apply {
            text = "Allow recent calls on PC"
            setOnClickListener {
                if (trustedStore.current() == null) {
                    status.text = "Pair a desktop first"
                    return@setOnClickListener
                }
                requestPermissions(arrayOf(Manifest.permission.READ_CALL_LOG),
                    REQUEST_CALLS_PERMISSION)
            }
        }
        column.addView(callsAllowButton)

        column = addCard(screen, "Files from PC")
        saveFolderStatus = TextView(this).apply {
            text = phoneSaveFolderLabel()
        }
        column.addView(saveFolderStatus)
        column.addView(TextView(this).apply {
            text = "Choose a subfolder with the system picker. Android 11 and later do not allow selecting the Downloads root."
        })
        column.addView(Button(this).apply {
            text = "Choose phone save folder"
            setOnClickListener {
                startActivityForResult(Intent(Intent.ACTION_OPEN_DOCUMENT_TREE),
                    REQUEST_SAVE_FOLDER)
            }
        })
        column.addView(Button(this).apply {
            text = "Use default Downloads/LinkDeck folder"
            setOnClickListener {
                try {
                    PhoneSaveDestination(this@MainActivity).useDefault()
                    saveFolderStatus.text = phoneSaveFolderLabel()
                    status.text = "Desktop files will save to Downloads/LinkDeck"
                } catch (failure: Exception) {
                    status.text = "Could not reset save folder: ${failure.message ?: "storage error"}"
                }
            }
        })
        column.addView(Button(this).apply {
            text = "Check files from desktop"
            setOnClickListener {
                if (!localNetworkReady()) return@setOnClickListener
                val desktop = trustedStore.current()
                if (desktop == null) {
                    status.text = "Pair a desktop first"
                    return@setOnClickListener
                }
                status.text = "Checking queued files…"
                worker.execute {
                    try {
                        val files = PairingClient().fetchDesktopFiles(desktop)
                        runOnUiThread { showDesktopFiles(desktop, files) }
                    } catch (failure: Exception) {
                        runOnUiThread {
                            status.text = "Cannot check desktop files: ${failure.message ?: "network error"}"
                        }
                    }
                }
            }
        })
        desktopFiles = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        column.addView(desktopFiles)
        column.addView(Button(this).apply {
            text = "Discard incomplete phone downloads"
            setOnClickListener {
                isEnabled = false
                status.text = "Clearing incomplete phone downloads…"
                worker.execute {
                    try {
                        val cleared = PairingClient().clearIncompleteDownloads(this@MainActivity)
                        runOnUiThread {
                            status.text = "Discarded ${cleared.files} incomplete download(s) " +
                                "and freed ${cleared.bytes} bytes"
                            isEnabled = true
                        }
                    } catch (failure: Exception) {
                        runOnUiThread {
                            status.text = "Cannot clear incomplete downloads: " +
                                (failure.message ?: "storage error")
                            isEnabled = true
                        }
                    }
                }
            }
        })
        screen.removeView(photosCard)
        screen.addView(photosCard, 1)
        screen.removeView(peopleCard)
        screen.addView(peopleCard, 2)
        screen.removeView(shareCard)
        screen.addView(shareCard, 3)
        if (trustedStore.current() == null) {
            screen.removeView(connectCard)
            screen.addView(connectCard, 1)
        }
        updatePhoneDataControls()
        styleTree(screen)
        readPairingLink(intent)
        readSharedIntent(intent)
        if (trustedStore.current() != null && trustedStore.autoConnectEnabled()
            && (Build.VERSION.SDK_INT < 37 || checkSelfPermission(
                "android.permission.ACCESS_LOCAL_NETWORK") == PackageManager.PERMISSION_GRANTED)) {
            startBackgroundConnection()
        }
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        setIntent(intent)
        readPairingLink(intent)
        readSharedIntent(intent)
    }

    @Deprecated("Android Activity result callback is sufficient without an AndroidX dependency")
    override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?) {
        super.onActivityResult(requestCode, resultCode, data)
        if (requestCode == REQUEST_SAVE_FOLDER) {
            if (resultCode == RESULT_OK && data?.data != null) {
                try {
                    PhoneSaveDestination(this).useFolder(data.data!!, data.flags)
                    saveFolderStatus.text = phoneSaveFolderLabel()
                    status.text = "Custom phone save folder selected"
                } catch (failure: Exception) {
                    status.text = "Could not use folder: ${failure.message ?: "permission error"}"
                }
            }
            return
        }
    }

    private fun sendSharedUris(uris: List<Uri>, sharedMime: String?) {
        if (trustedStore.current() == null) {
            status.text = "Pair a desktop first, then share again"
            return
        }
        transferRows.removeAllViews()
        for (uri in uris.take(20)) {
            val progress = TextView(this).apply { text = "Preparing shared item…" }
            val retry = Button(this).apply {
                text = "Retry transfer"
                visibility = View.GONE
            }
            transferRows.addView(progress)
            transferRows.addView(retry)
            worker.execute {
                try {
                    val mime = contentResolver.getType(uri) ?: sharedMime.orEmpty()
                    val purpose = if (mime.startsWith("image/") || mime.startsWith("video/"))
                        "photo" else "file"
                    val prepared = PairingClient().prepareDocument(this, uri, purpose)
                    runOnUiThread {
                        progress.text = "${prepared.fileName}: waiting for PC approval"
                        retry.setOnClickListener {
                            retry.visibility = View.GONE
                            sendPreparedDocument(prepared, progress, retry)
                        }
                    }
                    transferPreparedDocument(prepared, progress, retry)
                } catch (failure: Exception) {
                    runOnUiThread {
                        progress.text = "Could not prepare share: ${failure.message ?: "read error"}"
                    }
                }
            }
        }
        status.text = if (uris.size > 20) "Sending the first 20 shared items"
            else "Sending ${uris.size} shared item(s) to PC"
        styleTree(transferRows)
    }

    private fun sendPreparedDocument(document: PairingClient.PreparedDocument,
        progress: TextView, retry: Button) {
        worker.execute { transferPreparedDocument(document, progress, retry) }
    }

    private fun transferPreparedDocument(document: PairingClient.PreparedDocument,
        progress: TextView, retry: Button) {
        val desktop = trustedStore.current()
        if (desktop == null) {
            runOnUiThread { progress.text = "Desktop is no longer paired" }
            return
        }
        try {
            var lastUpdate = 0L
            val savedName = PairingClient().sendDocument(this, desktop, document) { sent, total ->
                val now = SystemClock.elapsedRealtime()
                if (now - lastUpdate >= 250 || sent == total) {
                    lastUpdate = now
                    runOnUiThread {
                        progress.text = "${document.fileName}: $sent / $total bytes"
                    }
                }
            }
            runOnUiThread {
                progress.text = if (document.purpose == "photo")
                    "$savedName imported to desktop Pictures/LinkDeck"
                else "$savedName saved in the desktop inbox"
                retry.visibility = Button.GONE
            }
        } catch (failure: Exception) {
            runOnUiThread {
                progress.text = "${document.fileName}: ${failure.message ?: "transfer failed"}"
                retry.visibility = Button.VISIBLE
            }
        }
    }

    @Synchronized private fun savedDesktopFileIds(): MutableSet<String> =
        getSharedPreferences("saved_desktop_files", MODE_PRIVATE)
            .getStringSet("ids", emptySet())?.toMutableSet() ?: mutableSetOf()

    @Synchronized private fun markDesktopFileSaved(id: String, saved: Boolean) {
        val ids = savedDesktopFileIds()
        if (saved) ids.add(id) else ids.remove(id)
        require(getSharedPreferences("saved_desktop_files", MODE_PRIVATE).edit()
            .putStringSet("ids", ids).commit()) { "Cannot persist saved-file state" }
    }

    private fun showDesktopFiles(desktop: org.linkdeck.app.pairing.TrustedDesktop,
        files: List<PairingClient.DesktopFile>) {
        desktopFiles.removeAllViews()
        status.text = if (files.isEmpty()) "No desktop files are waiting"
            else "${files.size} desktop file(s) waiting"
        for (file in files) {
            val progress = TextView(this).apply {
                text = "${file.fileName} · ${file.size} bytes"
                maxLines = 2
            }
            val save = Button(this).apply {
                text = if (savedDesktopFileIds().contains(file.id))
                    "Confirm saved file" else if (PhoneSaveDestination(this@MainActivity)
                        .hasCustomFolder()) "Save to selected folder"
                    else "Save to Downloads/LinkDeck"
            }
            desktopFiles.addView(progress)
            desktopFiles.addView(save)
            save.setOnClickListener {
                save.isEnabled = false
                worker.execute {
                    try {
                        var savedName = file.fileName
                        if (!savedDesktopFileIds().contains(file.id)) {
                            val ready = PairingClient().downloadDesktopFile(this, desktop, file) {
                                received, total ->
                                runOnUiThread {
                                    progress.text = "${file.fileName}: $received / $total bytes"
                                }
                            }
                            savedName = PairingClient().publishDesktopFile(this, file, ready)
                            markDesktopFileSaved(file.id, true)
                        }
                        try {
                            PairingClient().acknowledgeDesktopFile(desktop, file.id)
                            markDesktopFileSaved(file.id, false)
                            PairingClient().clearVerifiedDownload(this, file.id)
                            runOnUiThread {
                                progress.text = "$savedName saved on phone"
                                save.visibility = Button.GONE
                            }
                        } catch (failure: Exception) {
                            runOnUiThread {
                                progress.text = "Saved on phone. Desktop acknowledgement failed: ${failure.message ?: "network error"}"
                                save.text = "Retry acknowledgement"
                                save.isEnabled = true
                            }
                        }
                    } catch (failure: Exception) {
                        runOnUiThread {
                            progress.text = "${file.fileName}: ${failure.message ?: "download failed"}"
                            save.text = "Retry save"
                            save.isEnabled = true
                        }
                    }
                }
            }
        }
        styleTree(desktopFiles)
    }

    private fun showDesktopShares(desktop: org.linkdeck.app.pairing.TrustedDesktop,
        items: List<PairingClient.DesktopShare>) {
        incomingShares.removeAllViews()
        status.text = if (items.isEmpty()) "No shares are waiting on the desktop"
            else "${items.size} shared item(s) waiting"
        for (item in items) {
            incomingShares.addView(TextView(this).apply {
                text = item.text
                maxLines = 3
            })
            incomingShares.addView(Button(this).apply {
                text = "Copy and acknowledge"
                setOnClickListener {
                    getSystemService(ClipboardManager::class.java).setPrimaryClip(
                        ClipData.newPlainText("LinkDeck share", item.text))
                    isEnabled = false
                    worker.execute {
                        try {
                            PairingClient().acknowledgeDesktopShare(desktop, item.id)
                            runOnUiThread { status.text = "Copied from desktop" }
                        } catch (failure: Exception) {
                            runOnUiThread {
                                status.text = "Copied; desktop acknowledgement failed and may reappear"
                            }
                        }
                    }
                }
            })
        }
        styleTree(incomingShares)
    }

    override fun onResume() {
        super.onResume()
        updateWallpaperStatus()
        updatePhoneDataControls()
        if (trustedStore.current() != null && trustedStore.autoConnectEnabled()
            && (Build.VERSION.SDK_INT < 37 || checkSelfPermission(
                "android.permission.ACCESS_LOCAL_NETWORK") == PackageManager.PERMISSION_GRANTED)) {
            try {
                startBackgroundConnection()
            } catch (_: RuntimeException) {
                status.text = "Background connection could not start; tap Keep connected"
            }
        }
        notificationAccessStatus.text = if (hasNotificationAccess())
            "Android notification access granted" else "Android notification access required"
        if (!hasNotificationAccess() && forwardingToggle.isChecked)
            forwardingToggle.isChecked = false
        renderNotificationApps()
        if (trustedStore.current() != null && trustedStore.autoConnectEnabled())
            requestPhoneDataSync()
    }

    private fun updateWallpaperStatus() {
        if (!::wallpaperStatus.isInitialized) return
        val wallpaper = PhoneWallpaper(this)
        wallpaperStatus.text = if (!wallpaper.enabled) "Wallpaper sync is off"
            else if (!wallpaper.hasAccess()) "Allow wallpaper access below to sync the current image"
            else "Wallpaper preview will sync while connected. Live wallpapers cannot be copied."
    }

    private fun photoAccessLabel(): String {
        val library = PhoneMediaLibrary(this)
        if (!library.enabled) return "Photo sharing is off"
        if (!library.hasAccess()) return "Photo permission removed in Android settings"
        if (Build.VERSION.SDK_INT < 33)
            return "All photos and videos can appear on PC"
        val images = checkSelfPermission(Manifest.permission.READ_MEDIA_IMAGES) ==
            PackageManager.PERMISSION_GRANTED
        val videos = checkSelfPermission(Manifest.permission.READ_MEDIA_VIDEO) ==
            PackageManager.PERMISSION_GRANTED
        return when {
            images && videos -> "All photos and videos can appear on PC"
            Build.VERSION.SDK_INT >= 34 && checkSelfPermission(
                Manifest.permission.READ_MEDIA_VISUAL_USER_SELECTED) ==
                PackageManager.PERMISSION_GRANTED ->
                "Only photos and videos selected in Android can appear on PC"
            images -> "All photos can appear on PC"
            else -> "All videos can appear on PC"
        }
    }

    private fun contactsAccessLabel(): String {
        val people = PhonePeople(this)
        return if (people.contactsEnabled && people.canReadContacts())
            "Contacts can appear on PC"
        else if (people.contactsEnabled) "Contact permission removed in Android settings"
        else "Contact sharing is off"
    }

    private fun callsAccessLabel(): String {
        val people = PhonePeople(this)
        return if (people.callsEnabled && people.canReadCalls())
            "Recent calls can appear on PC"
        else if (people.callsEnabled) "Call permission removed in Android settings"
        else "Recent call sharing is off"
    }

    private fun updatePhoneDataControls() {
        val library = PhoneMediaLibrary(this)
        val mediaEnabled = library.enabled
        val people = PhonePeople(this)
        photoAccessStatus.text = photoAccessLabel()
        contactsAccessStatus.text = contactsAccessLabel()
        callsAccessStatus.text = callsAccessLabel()
        photoAllowButton.visibility = if (!mediaEnabled || !library.hasAccess())
            View.VISIBLE else View.GONE
        contactsAllowButton.visibility = if (!people.contactsEnabled || !people.canReadContacts())
            View.VISIBLE else View.GONE
        callsAllowButton.visibility = if (!people.callsEnabled || !people.canReadCalls())
            View.VISIBLE else View.GONE
        photoSettingsButton.visibility = if (mediaEnabled && library.hasAccess())
            View.VISIBLE else View.GONE
        photoStopButton.visibility = if (mediaEnabled) View.VISIBLE else View.GONE
        contactsStopButton.visibility = if (people.contactsEnabled) View.VISIBLE else View.GONE
        callsStopButton.visibility = if (people.callsEnabled) View.VISIBLE else View.GONE
    }

    private fun requestPhoneDataSync() {
        if (trustedStore.current() == null) return
        if (!trustedStore.autoConnectEnabled()) {
            status.text = "Turn on Keep connected to sync with your PC"
            return
        }
        try {
            startForegroundService(Intent(this, DesktopConnectionService::class.java)
                .setAction(DesktopConnectionService.ACTION_SYNC))
        } catch (_: RuntimeException) {
            status.text = "Open LinkDeck again when the PC is available to sync"
        }
    }

    private fun openAppPermissionSettings() {
        startActivity(Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS,
            Uri.parse("package:$packageName")))
    }

    private fun hasNotificationAccess(): Boolean =
        getSystemService(NotificationManager::class.java).isNotificationListenerAccessGranted(
            ComponentName(this, LinkDeckNotificationListener::class.java))

    private fun renderNotificationApps() {
        notificationApps.removeAllViews()
        val preferences = NotificationPreferences(this)
        val packages = preferences.observedPackages().sorted()
        if (packages.isEmpty()) {
            notificationApps.addView(TextView(this).apply {
                text = "Apps will appear here after they post a notification."
            })
            styleTree(notificationApps)
            return
        }
        for (packageName in packages) {
            val label = try {
                packageManager.getApplicationLabel(
                    packageManager.getApplicationInfo(packageName, 0)).toString()
            } catch (_: Exception) {
                packageName
            }
            notificationApps.addView(CheckBox(this).apply {
                text = "$label ($packageName)"
                isChecked = packageName in preferences.allowedPackages()
                setOnCheckedChangeListener { _, selected ->
                    preferences.setAllowed(packageName, selected)
                }
            })
        }
        styleTree(notificationApps)
    }

    private fun readSharedIntent(intent: Intent) {
        if (intent.action != Intent.ACTION_SEND
            && intent.action != Intent.ACTION_SEND_MULTIPLE) return
        intent.getStringExtra(Intent.EXTRA_TEXT)?.let { value ->
            if (value.toByteArray(Charsets.UTF_8).size <= 16384) {
                sharedText.setText(value)
                status.text = "Review shared text, then tap Send to desktop"
            } else status.text = "Shared text is too large"
        }
        val uris = LinkedHashSet<Uri>()
        val clipCount = intent.clipData?.itemCount ?: 0
        intent.clipData?.let { clip ->
            for (index in 0 until minOf(clip.itemCount, 20))
                clip.getItemAt(index).uri?.let(uris::add)
        }
        if (intent.action == Intent.ACTION_SEND) {
            val single = if (Build.VERSION.SDK_INT >= 33)
                intent.getParcelableExtra(Intent.EXTRA_STREAM, Uri::class.java)
            else {
                @Suppress("DEPRECATION")
                intent.getParcelableExtra<Uri>(Intent.EXTRA_STREAM)
            }
            single?.let(uris::add)
        } else {
            val multiple = if (Build.VERSION.SDK_INT >= 33)
                intent.getParcelableArrayListExtra(Intent.EXTRA_STREAM, Uri::class.java)
            else {
                @Suppress("DEPRECATION")
                intent.getParcelableArrayListExtra<Uri>(Intent.EXTRA_STREAM)
            }
            multiple?.forEach(uris::add)
        }
        val shared = uris.filter { it.scheme == "content" }.take(20)
        if (shared.isNotEmpty()) {
            transferRows.removeAllViews()
            transferRows.addView(TextView(this).apply {
                text = "${shared.size} item(s) received from Android Share"
            })
            transferRows.addView(Button(this).apply {
                text = "Send shared items to PC"
                setOnClickListener {
                    if (!localNetworkReady()) return@setOnClickListener
                    sendSharedUris(shared, intent.type)
                }
            })
            styleTree(transferRows)
            status.text = if (clipCount > 20 || uris.size > 20)
                "Only the first 20 items can be sent at once"
            else "Review the shared items, then send to your PC"
        }
        if (intent.hasExtra(Intent.EXTRA_TEXT) || shared.isNotEmpty()) {
            scroll.post { scroll.smoothScrollTo(0, (shareCard.top - dp(16)).coerceAtLeast(0)) }
        }
    }

    private fun readPairingLink(intent: Intent) {
        if (intent.action != Intent.ACTION_VIEW || intent.data?.scheme != "linkdeck"
            || intent.data?.host != "pair") return
        try {
            val invitation = intent.dataString ?: return
            PairingCode.parse(invitation)
            pairingText.setText(invitation)
            val screen = scroll.getChildAt(0) as LinearLayout
            if (screen.indexOfChild(connectCard) != 1) {
                screen.removeView(connectCard)
                screen.addView(connectCard, 1)
            }
            scroll.post { scroll.scrollTo(0, 0) }
            status.text = "Invitation received. Tap Pair with desktop."
        } catch (_: Exception) {
            status.text = "Invalid or expired pairing link"
        }
    }

    private fun localNetworkReady(): Boolean {
        if (Build.VERSION.SDK_INT < 37) return true
        val permission = "android.permission.ACCESS_LOCAL_NETWORK"
        if (checkSelfPermission(permission) == PackageManager.PERMISSION_GRANTED) return true
        requestPermissions(arrayOf(permission), 1001)
        status.text = "Local-network permission is needed to connect to your PC"
        return false
    }

    private fun startBackgroundConnection(reconnect: Boolean = false) {
        val service = Intent(this, DesktopConnectionService::class.java)
        if (reconnect) service.action = DesktopConnectionService.ACTION_RECONNECT
        startForegroundService(service)
    }

    override fun onRequestPermissionsResult(
        requestCode: Int, permissions: Array<out String>, grantResults: IntArray,
    ) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults)
        if (requestCode == 1001) {
            status.text = if (grantResults.firstOrNull() == PackageManager.PERMISSION_GRANTED)
                "Local-network permission granted. Retry the connection."
            else "Local-network access denied; enable it in Android settings"
        } else if (requestCode == REQUEST_MEDIA_PERMISSION) {
            val library = PhoneMediaLibrary(this)
            if (library.hasAccess()) {
                synchronized(SelectedMediaCatalog.syncLock) {
                    SelectedMediaCatalog(this).clearLocalAccess()
                }
                library.enabled = true
                status.text = "Syncing allowed photos to PC"
                requestPhoneDataSync()
            } else status.text = "Photo access was not granted"
            updatePhoneDataControls()
        } else if (requestCode == REQUEST_WALLPAPER_PERMISSION) {
            updateWallpaperStatus()
        } else if (requestCode == REQUEST_CONTACTS_PERMISSION) {
            val people = PhonePeople(this)
            if (people.canReadContacts()) {
                people.contactsEnabled = true
                status.text = "Syncing contacts to PC"
                requestPhoneDataSync()
            } else status.text = "Contact access was not granted"
            updatePhoneDataControls()
        } else if (requestCode == REQUEST_CALLS_PERMISSION) {
            val people = PhonePeople(this)
            if (people.canReadCalls()) {
                people.callsEnabled = true
                status.text = "Syncing recent calls to PC"
                requestPhoneDataSync()
            } else status.text = "Recent call access was not granted"
            updatePhoneDataControls()
        }
    }

    override fun onDestroy() {
        discovery.stop()
        worker.shutdownNow()
        super.onDestroy()
    }

    companion object {
        private const val REQUEST_SAVE_FOLDER = 2004
        private const val REQUEST_MEDIA_PERMISSION = 2005
        private const val REQUEST_CONTACTS_PERMISSION = 2006
        private const val REQUEST_CALLS_PERMISSION = 2007
        private const val REQUEST_WALLPAPER_PERMISSION = 2008
        private const val INLINE_ACTION_TAG = "inline_action"
    }

    private fun phoneSaveFolderLabel(): String =
        if (PhoneSaveDestination(this).hasCustomFolder())
            "Desktop files save to your selected folder. If Android access expires, choose it again."
        else "Desktop files save to Downloads/LinkDeck by default."

    private fun dp(value: Int): Int = (value * resources.displayMetrics.density).toInt()

    private fun accessRow(label: TextView, action: Button): LinearLayout =
        LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            addView(label, LinearLayout.LayoutParams(0,
                ViewGroup.LayoutParams.WRAP_CONTENT, 1f))
            addView(action, LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply {
                leftMargin = dp(8)
            })
        }

    private fun addCard(screen: LinearLayout, title: String = ""): LinearLayout {
        val card = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(18), dp(16), dp(18), dp(16))
            background = GradientDrawable().apply {
                setColor(Color.rgb(27, 48, 56))
                cornerRadius = dp(18).toFloat()
            }
        }
        screen.addView(card, LinearLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply {
            bottomMargin = dp(12)
        })
        if (title.isNotEmpty()) card.addView(TextView(this).apply {
            text = title
            textSize = 21f
            setTypeface(typeface, Typeface.BOLD)
        })
        return card
    }

    private fun styleTree(view: View) {
        when (view) {
            is Button -> {
                view.setAllCaps(false)
                view.textSize = 15f
                val inline = view.tag == INLINE_ACTION_TAG
                view.minHeight = dp(if (inline) 40 else 48)
                view.setPadding(dp(if (inline) 10 else 14), dp(9),
                    dp(if (inline) 10 else 14), dp(9))
                val label = view.text.toString()
                val primary = label.startsWith("Allow") || label.startsWith("Pair")
                    || label.startsWith("Send")
                val danger = label.startsWith("Forget") || label.startsWith("Discard")
                view.setTextColor(if (inline) Color.rgb(211, 228, 222)
                    else if (primary) Color.rgb(15, 48, 40)
                    else Color.rgb(238, 246, 243))
                view.background = GradientDrawable().apply {
                    setColor(when {
                        inline -> Color.TRANSPARENT
                        primary -> Color.rgb(114, 221, 186)
                        danger -> Color.rgb(82, 53, 58)
                        else -> Color.rgb(40, 67, 74)
                    })
                    if (inline) setStroke(dp(1), Color.rgb(87, 120, 122))
                    cornerRadius = dp(12).toFloat()
                }
                (view.layoutParams as? LinearLayout.LayoutParams)?.let {
                    if (!inline) {
                        it.width = ViewGroup.LayoutParams.MATCH_PARENT
                        it.topMargin = dp(8)
                    }
                    view.layoutParams = it
                }
            }
            is EditText -> {
                view.setTextColor(Color.rgb(238, 246, 243))
                view.setHintTextColor(Color.rgb(142, 171, 165))
                view.setPadding(dp(12), dp(10), dp(12), dp(10))
                view.background = GradientDrawable().apply {
                    setColor(Color.rgb(36, 60, 67))
                    setStroke(dp(1), Color.rgb(62, 94, 99))
                    cornerRadius = dp(10).toFloat()
                }
            }
            is CheckBox -> view.setTextColor(Color.rgb(238, 246, 243))
            is TextView -> {
                view.setTextColor(if (view.textSize / resources.displayMetrics.scaledDensity
                    >= 18f) Color.rgb(238, 246, 243)
                    else Color.rgb(171, 196, 190))
                if (view.textSize / resources.displayMetrics.scaledDensity >= 18f)
                    view.setTypeface(view.typeface, Typeface.BOLD)
            }
        }
        if (view is ViewGroup) {
            for (index in 0 until view.childCount) styleTree(view.getChildAt(index))
        }
    }

}
