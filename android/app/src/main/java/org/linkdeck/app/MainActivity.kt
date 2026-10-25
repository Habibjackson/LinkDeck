package org.linkdeck.app

import android.Manifest
import android.app.Activity
import android.app.NotificationManager
import android.content.ComponentName
import android.content.ClipData
import android.content.ClipboardManager
import android.content.Intent
import android.content.pm.PackageManager
import android.os.Build
import android.os.Bundle
import android.os.SystemClock
import android.provider.Settings
import android.provider.MediaStore
import android.util.Log
import android.view.ViewGroup
import android.widget.Button
import android.widget.CheckBox
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import android.net.Uri
import android.text.InputFilter
import org.linkdeck.app.discovery.DesktopDiscovery
import org.linkdeck.app.connection.DesktopConnectionService
import org.linkdeck.app.pairing.PairingCode
import org.linkdeck.app.pairing.PairingClient
import org.linkdeck.app.pairing.SelectedMediaCatalog
import org.linkdeck.app.pairing.PhoneSaveDestination
import org.linkdeck.app.pairing.TrustedDesktopStore
import org.linkdeck.app.notifications.LinkDeckNotificationListener
import org.linkdeck.app.notifications.NotificationPreferences
import java.util.Base64
import java.util.concurrent.Executors

class MainActivity : Activity() {
    private lateinit var status: TextView
    private lateinit var candidates: TextView
    private lateinit var discovery: DesktopDiscovery
    private lateinit var trustedStore: TrustedDesktopStore
    private lateinit var pairingText: EditText
    private lateinit var sharedText: EditText
    private lateinit var notificationAccessStatus: TextView
    private lateinit var notificationApps: LinearLayout
    private lateinit var forwardingToggle: CheckBox
    private lateinit var transferRows: LinearLayout
    private lateinit var mediaImportRows: LinearLayout
    private lateinit var mediaBrowseRows: LinearLayout
    private lateinit var selectedMediaCountStatus: TextView
    private lateinit var desktopFiles: LinearLayout
    private lateinit var saveFolderStatus: TextView
    private lateinit var incomingShares: LinearLayout
    private var manualAddress: String? = null
    private var browseGeneration = 0
    private val worker = Executors.newFixedThreadPool(2)

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val column = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(32, 32, 32, 32)
        }
        val scroll = ScrollView(this).apply { addView(column) }
        setContentView(scroll)
        trustedStore = TrustedDesktopStore(this)

        column.addView(TextView(this).apply {
            text = "LinkDeck"
            textSize = 28f
        })
        status = TextView(this).apply {
            text = if (trustedStore.current() == null) "No desktop is paired"
                else "Desktop paired. Tap Check connection to verify it is available."
        }
        column.addView(status)
        candidates = TextView(this).apply { text = "No desktop discovered" }
        column.addView(candidates)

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
                val invitation = try {
                    val parsed = PairingCode.parse(pairingText.text.toString())
                    manualAddress?.let { parsed.withHost(it) } ?: parsed
                } catch (_: Exception) {
                    status.text = "Invalid or expired pairing invitation"
                    return@setOnClickListener
                }
                status.text = "Connecting securely to desktop…"
                worker.execute {
                    try {
                        val trusted = PairingClient().enroll(invitation, Build.MODEL) {
                            runOnUiThread {
                                status.text = "Check the desktop and approve this phone"
                            }
                        }
                        trustedStore.save(trusted)
                        runOnUiThread {
                            status.text = "Paired and authenticated with desktop"
                            startBackgroundConnection()
                        }
                    } catch (failure: Exception) {
                        Log.e("LinkDeckPairing", "Enrollment failed", failure)
                        runOnUiThread {
                            status.text = "Pairing failed: ${failure.message ?: "connection error"}"
                        }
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
                    selectedMediaCountStatus.text = selectedMediaCountLabel()
                    trustedStore.clear()
                    startService(Intent(this@MainActivity, DesktopConnectionService::class.java)
                        .setAction(DesktopConnectionService.ACTION_STOP))
                    status.text = "Desktop forgotten on this phone"
                } catch (failure: Exception) {
                    status.text = "Could not forget desktop: ${failure.message ?: "storage error"}"
                }
            }
        })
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
        column.addView(TextView(this).apply { text = "Send files"; textSize = 18f })
        column.addView(Button(this).apply {
            text = "Choose files to send"
            setOnClickListener {
                if (!localNetworkReady()) return@setOnClickListener
                if (trustedStore.current() == null) {
                    status.text = "Pair a desktop first"
                    return@setOnClickListener
                }
                startActivityForResult(Intent(Intent.ACTION_OPEN_DOCUMENT).apply {
                    addCategory(Intent.CATEGORY_OPENABLE)
                    type = "*/*"
                    putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true)
                }, REQUEST_DOCUMENTS)
            }
        })
        transferRows = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        column.addView(transferRows)
        column.addView(TextView(this).apply {
            text = "Select photos for desktop browsing"
            textSize = 18f
        })
        column.addView(TextView(this).apply {
            text = "This shares a small preview. Originals stay on this phone until you request an import from desktop."
        })
        column.addView(Button(this).apply {
            text = "Choose photos to browse on desktop"
            setOnClickListener {
                if (!localNetworkReady()) return@setOnClickListener
                if (trustedStore.current() == null) {
                    status.text = "Pair a desktop first"
                    return@setOnClickListener
                }
                browseGeneration++
                mediaBrowseRows.removeAllViews()
                mediaBrowseRows.addView(TextView(this@MainActivity).apply {
                    text = "Waiting for browsing selection…"
                })
                startActivityForResult(Intent(Intent.ACTION_OPEN_DOCUMENT).apply {
                    addCategory(Intent.CATEGORY_OPENABLE)
                    type = "*/*"
                    putExtra(Intent.EXTRA_MIME_TYPES,
                        arrayOf("image/*", "video/*"))
                    putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true)
                }, REQUEST_BROWSE_MEDIA)
            }
        })
        mediaBrowseRows = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        column.addView(mediaBrowseRows)
        selectedMediaCountStatus = TextView(this).apply {
            text = selectedMediaCountLabel()
        }
        column.addView(selectedMediaCountStatus)
        column.addView(Button(this).apply {
            text = "Clear selected photo browsing access"
            setOnClickListener {
                isEnabled = false
                browseGeneration++
                val generation = browseGeneration
                mediaBrowseRows.removeAllViews()
                mediaBrowseRows.addView(TextView(this@MainActivity).apply {
                    text = "Clearing browsing access…"
                })
                val desktop = trustedStore.current()
                worker.execute {
                    try {
                        val (cleared, desktopCleared) = synchronized(
                            SelectedMediaCatalog.syncLock) {
                            val catalog = SelectedMediaCatalog(this@MainActivity)
                            val count = catalog.clearLocalAccess()
                            if (desktop != null) {
                                try {
                                    PairingClient().clearSelectedMedia(desktop)
                                    catalog.markDesktopCleared()
                                } catch (_: Exception) {
                                    // Reconcile the desktop catalog on the next connection.
                                }
                            }
                            count to !catalog.pendingDesktopClear()
                        }
                        runOnUiThread {
                            val message = "Released access to $cleared selected item(s). " +
                                (if (desktopCleared) "Desktop catalog cleared."
                                else "Desktop catalog removal will sync when connected.")
                            if (generation == browseGeneration) {
                                mediaBrowseRows.removeAllViews()
                                mediaBrowseRows.addView(TextView(this@MainActivity).apply {
                                    text = message
                                })
                                selectedMediaCountStatus.text = selectedMediaCountLabel()
                                status.text = message
                            }
                            isEnabled = true
                        }
                    } catch (failure: Exception) {
                        runOnUiThread {
                            if (generation == browseGeneration) {
                                val message = "Could not clear selected access: " +
                                    (failure.message ?: "storage error")
                                mediaBrowseRows.removeAllViews()
                                mediaBrowseRows.addView(TextView(this@MainActivity).apply {
                                    text = message
                                })
                                status.text = message
                            }
                            isEnabled = true
                        }
                    }
                }
            }
        })
        column.addView(TextView(this).apply {
            text = "Import originals to desktop now"
            textSize = 18f
        })
        column.addView(TextView(this).apply {
            text = "This sends original files immediately and asks for desktop approval."
        })
        column.addView(Button(this).apply {
            text = "Send photos to desktop now"
            setOnClickListener {
                if (!localNetworkReady()) return@setOnClickListener
                if (trustedStore.current() == null) {
                    status.text = "Pair a desktop first"
                    return@setOnClickListener
                }
                mediaImportRows.removeAllViews()
                mediaImportRows.addView(TextView(this@MainActivity).apply {
                    text = "Waiting for immediate import selection…"
                })
                if (Build.VERSION.SDK_INT >= 33) {
                    val limit = minOf(2, MediaStore.getPickImagesMaxLimit())
                    startActivityForResult(Intent(MediaStore.ACTION_PICK_IMAGES).apply {
                        if (limit > 1) putExtra(MediaStore.EXTRA_PICK_IMAGES_MAX, limit)
                    }, REQUEST_PHOTOS)
                } else {
                    startActivityForResult(Intent(Intent.ACTION_OPEN_DOCUMENT).apply {
                        addCategory(Intent.CATEGORY_OPENABLE)
                        type = "*/*"
                        putExtra(Intent.EXTRA_MIME_TYPES,
                            arrayOf("image/*", "video/*"))
                        putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true)
                    }, REQUEST_PHOTOS)
                }
            }
        })
        mediaImportRows = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        column.addView(mediaImportRows)
        column.addView(TextView(this).apply {
            text = "Files from desktop"; textSize = 18f
        })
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
        if (requestCode != REQUEST_DOCUMENTS && requestCode != REQUEST_PHOTOS
            && requestCode != REQUEST_BROWSE_MEDIA)
            return
        if (resultCode != RESULT_OK || data == null) {
            val target = when (requestCode) {
                REQUEST_BROWSE_MEDIA -> mediaBrowseRows
                REQUEST_PHOTOS -> mediaImportRows
                else -> transferRows
            }
            target.removeAllViews()
            if (requestCode == REQUEST_BROWSE_MEDIA || requestCode == REQUEST_PHOTOS)
                target.addView(TextView(this).apply {
                    text = if (requestCode == REQUEST_BROWSE_MEDIA)
                        "No photos chosen for desktop browsing"
                    else "No photos chosen for immediate import"
                })
            return
        }
        if (requestCode == REQUEST_BROWSE_MEDIA) {
            mediaBrowseRows.removeAllViews()
            val generation = browseGeneration
            val desktop = trustedStore.current() ?: return
            val selected = mutableListOf<Uri>()
            data.clipData?.let { clip ->
                for (index in 0 until minOf(clip.itemCount, 20))
                    selected.add(clip.getItemAt(index).uri)
            }
            if (selected.isEmpty()) data.data?.let(selected::add)
            if (selected.isEmpty()) {
                mediaBrowseRows.addView(TextView(this).apply {
                    text = "No photos chosen for desktop browsing"
                })
                return
            }
            for (uri in selected) {
                val progress = TextView(this).apply {
                    text = "Preparing selected media preview…"
                }
                mediaBrowseRows.addView(progress)
                try {
                    contentResolver.takePersistableUriPermission(uri,
                        Intent.FLAG_GRANT_READ_URI_PERMISSION)
                } catch (_: SecurityException) {
                    progress.text = "Could not retain access to selected media"
                    continue
                }
                worker.execute {
                    try {
                        val item = synchronized(SelectedMediaCatalog.syncLock) {
                            val catalog = SelectedMediaCatalog(this)
                            if (catalog.pendingDesktopClear()) {
                                PairingClient().clearSelectedMedia(desktop)
                                catalog.markDesktopCleared()
                            }
                            val selectedItem = catalog.remember(uri)
                            PairingClient().uploadSelectedMedia(desktop, selectedItem,
                                catalog.thumbnailJpeg(uri))
                            selectedItem
                        }
                        runOnUiThread {
                            selectedMediaCountStatus.text = selectedMediaCountLabel()
                            if (generation == browseGeneration)
                                progress.text = "${item.fileName}: available for desktop browsing"
                        }
                    } catch (failure: Exception) {
                        runOnUiThread {
                            selectedMediaCountStatus.text = selectedMediaCountLabel()
                            if (generation == browseGeneration)
                                progress.text = "Selected media: ${failure.message ?: "cannot share preview"}"
                        }
                    }
                }
            }
            return
        }
        val purpose = if (requestCode == REQUEST_PHOTOS) "photo" else "file"
        val targetRows = if (purpose == "photo") mediaImportRows else transferRows
        targetRows.removeAllViews()
        val selected = mutableListOf<Uri>()
        data.clipData?.let { clip ->
            for (index in 0 until minOf(clip.itemCount, 2))
                selected.add(clip.getItemAt(index).uri)
        }
        if (selected.isEmpty()) data.data?.let(selected::add)
        if (selected.isEmpty()) {
            if (purpose == "photo") targetRows.addView(TextView(this).apply {
                text = "No photos chosen for immediate import"
            })
            return
        }
        for (uri in selected) {
            val progress = TextView(this).apply {
                text = if (purpose == "photo") "Preparing selected media…"
                    else "Preparing selected file…"
            }
            val retry = Button(this).apply {
                text = "Retry transfer"; visibility = Button.GONE
            }
            targetRows.addView(progress)
            targetRows.addView(retry)
            worker.execute {
                try {
                    val prepared = PairingClient().prepareDocument(this, uri, purpose)
                    runOnUiThread {
                        progress.text = "${prepared.fileName}: waiting for desktop approval"
                        retry.setOnClickListener {
                            retry.visibility = Button.GONE
                            sendPreparedDocument(prepared, progress, retry)
                        }
                    }
                    sendPreparedDocument(prepared, progress, retry)
                } catch (failure: Exception) {
                    runOnUiThread {
                        progress.text = "File preparation failed: ${failure.message ?: "read error"}"
                    }
                }
            }
        }
    }

    private fun sendPreparedDocument(document: PairingClient.PreparedDocument,
        progress: TextView, retry: Button) {
        val desktop = trustedStore.current()
        if (desktop == null) {
            progress.text = "Desktop is no longer paired"
            return
        }
        worker.execute {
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
    }

    override fun onResume() {
        super.onResume()
        selectedMediaCountStatus.text = selectedMediaCountLabel()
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
    }

    private fun selectedMediaCountLabel(): String =
        "Saved browsing selections: ${SelectedMediaCatalog(this).selectedCount()}"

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
    }

    private fun readSharedIntent(intent: Intent) {
        if (intent.action != Intent.ACTION_SEND || intent.type != "text/plain") return
        val value = intent.getStringExtra(Intent.EXTRA_TEXT) ?: return
        if (value.toByteArray(Charsets.UTF_8).size > 16384) {
            status.text = "Shared text is too large"
            return
        }
        sharedText.setText(value)
        status.text = "Review the text, then tap Send to desktop"
    }

    private fun readPairingLink(intent: Intent) {
        if (intent.action != Intent.ACTION_VIEW || intent.data?.scheme != "linkdeck"
            || intent.data?.host != "pair") return
        try {
            val encoded = intent.data?.getQueryParameter("data") ?: return
            require(encoded.length <= 4096)
            val decoded = String(Base64.getUrlDecoder().decode(encoded), Charsets.UTF_8)
            PairingCode.parse(decoded)
            pairingText.setText(decoded)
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
        status.text = "Local-network permission is needed for discovery"
        return false
    }

    private fun startBackgroundConnection() {
        startForegroundService(Intent(this, DesktopConnectionService::class.java))
    }

    override fun onRequestPermissionsResult(
        requestCode: Int, permissions: Array<out String>, grantResults: IntArray,
    ) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults)
        if (requestCode == 1001) {
            status.text = if (grantResults.firstOrNull() == PackageManager.PERMISSION_GRANTED)
                "Local-network permission granted; tap Find nearby desktops"
            else "Local-network access denied; enable it in Android settings"
        }
    }

    override fun onDestroy() {
        discovery.stop()
        worker.shutdownNow()
        super.onDestroy()
    }

    companion object {
        private const val REQUEST_DOCUMENTS = 2001
        private const val REQUEST_PHOTOS = 2002
        private const val REQUEST_BROWSE_MEDIA = 2003
        private const val REQUEST_SAVE_FOLDER = 2004
    }

    private fun phoneSaveFolderLabel(): String =
        if (PhoneSaveDestination(this).hasCustomFolder())
            "Desktop files save to your selected folder. If Android access expires, choose it again."
        else "Desktop files save to Downloads/LinkDeck by default."
}
