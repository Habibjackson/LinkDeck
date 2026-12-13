package org.linkdeck.app

import android.Manifest
import android.app.Activity
import android.content.Intent
import android.content.pm.PackageManager
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.view.inputmethod.InputMethodManager
import android.widget.LinearLayout
import android.window.OnBackInvokedCallback
import android.window.OnBackInvokedDispatcher
import com.journeyapps.barcodescanner.ScanIntentResult
import com.journeyapps.barcodescanner.ScanOptions
import org.linkdeck.app.connection.DesktopConnectionService
import org.linkdeck.app.connection.IncomingFileAlerts
import org.linkdeck.app.pairing.PairingCode
import org.linkdeck.app.pairing.PhoneMediaLibrary
import org.linkdeck.app.pairing.PhonePeople
import org.linkdeck.app.pairing.SelectedMediaCatalog
import org.linkdeck.app.pairing.TrustedDesktopStore
import org.linkdeck.app.ui.AppStyle
import org.linkdeck.app.ui.ConnectCard
import org.linkdeck.app.ui.HomeScreen
import org.linkdeck.app.ui.MobileLayout
import org.linkdeck.app.ui.MobilePage
import org.linkdeck.app.ui.ConnectionSettingsCard
import org.linkdeck.app.ui.DesktopFilesCard
import org.linkdeck.app.ui.NotificationsCard
import org.linkdeck.app.ui.PeopleCard
import org.linkdeck.app.ui.PhoneControlsCard
import org.linkdeck.app.ui.PhotosCard
import org.linkdeck.app.ui.RequestCodes
import org.linkdeck.app.ui.ScreenHost
import org.linkdeck.app.ui.ShareCard
import org.linkdeck.app.ui.TransferScreen
import org.linkdeck.app.ui.settingsScreen
import org.linkdeck.app.ui.WallpaperCard
import java.util.concurrent.Executors

/** Hosts phone screens and routes system intents and permission results to their controls. */
class MainActivity : Activity(), ScreenHost {
    private lateinit var layout: MobileLayout
    private lateinit var home: HomeScreen
    private lateinit var transfers: TransferScreen
    private lateinit var connectionSettings: ConnectionSettingsCard
    private lateinit var connectCard: ConnectCard
    private var page = MobilePage.HOME
    private var shareAfterPairing = false
    private val backStack = ArrayDeque<MobilePage>()
    private var backCallback: OnBackInvokedCallback? = null
    private lateinit var wallpaperCard: WallpaperCard
    private lateinit var notificationsCard: NotificationsCard
    private lateinit var shareCard: ShareCard
    private lateinit var photosCard: PhotosCard
    private lateinit var peopleCard: PeopleCard
    private lateinit var desktopFilesCard: DesktopFilesCard
    private val worker = Executors.newFixedThreadPool(2)

    override val activity: Activity get() = this
    override lateinit var trustedStore: TrustedDesktopStore
        private set

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        trustedStore = TrustedDesktopStore(this)
        layout = MobileLayout(this, ::navigate, ::goBack)
        window.statusBarColor = AppStyle.canvas
        window.navigationBarColor = AppStyle.surface
        setContentView(layout.root)

        connectCard = ConnectCard(this, ::openPairingScanner) {
            refreshConnection()
            if (shareAfterPairing) {
                shareAfterPairing = false
                openTransfers(false)
            } else if (page == MobilePage.PAIRING) navigate(MobilePage.HOME)
        }
        photosCard = PhotosCard(this)
        peopleCard = PeopleCard(this)
        shareCard = ShareCard(this)
        wallpaperCard = WallpaperCard(this)
        notificationsCard = NotificationsCard(this)
        desktopFilesCard = DesktopFilesCard(this)
        connectionSettings = ConnectionSettingsCard(this, { navigate(MobilePage.PAIRING) },
            connectCard::checkConnection, ::refreshConnection)
        home = HomeScreen(this, { navigate(MobilePage.CONNECTION) }, ::openTransfers)
        transfers = TransferScreen(this, shareCard, desktopFilesCard) {
            layout.showStatus("")
            layout.scrollToTop(MobilePage.TRANSFERS)
            if (transfers.isReceiving) desktopFilesCard.refresh()
        }

        AppStyle.styleTree(shareCard.card)
        AppStyle.styleTree(shareCard.receivedCard)
        AppStyle.styleTree(desktopFilesCard.card)
        layout.register(MobilePage.HOME, home.content)
        layout.register(MobilePage.TRANSFERS, transfers.content)
        layout.register(MobilePage.SETTINGS, settingsScreen(this, ::navigate))
        registerDetails(MobilePage.PAIRING, connectCard.card)
        registerDetails(MobilePage.CONNECTION, connectionSettings.card)
        registerDetails(MobilePage.PHONE_DATA, photosCard.card, peopleCard.card)
        registerDetails(MobilePage.NOTIFICATIONS, notificationsCard.card)
        registerDetails(MobilePage.PHONE_CONTROLS, PhoneControlsCard(this).card, wallpaperCard.card)

        savedInstanceState?.getStringArrayList("backStack")?.map(MobilePage::valueOf)
            ?.let(backStack::addAll)
        transfers.show(savedInstanceState?.getBoolean("receiving") ?: false)
        savedInstanceState?.getString("draft")?.let(shareCard::showSharedText)
        shareAfterPairing = savedInstanceState?.getBoolean("shareAfterPairing") ?: false
        refreshConnection()
        showPage(savedInstanceState?.getString("page")?.let(MobilePage::valueOf) ?: MobilePage.HOME)
        if (savedInstanceState == null || page == MobilePage.PAIRING) readPairingLink(intent)
        readSharedIntent(intent, open = savedInstanceState == null)
        if (savedInstanceState == null) reviewIncomingFiles(intent)
    }

    private fun registerDetails(page: MobilePage, vararg cards: LinearLayout) {
        val content = AppStyle.verticalList(this)
        for (card in cards) content.addView(card)
        AppStyle.styleTree(content)
        layout.register(page, content)
    }

    private fun navigate(destination: MobilePage) {
        if (destination == page) return
        if (!destination.isDetail) backStack.clear()
        else backStack.addLast(page)
        showPage(destination)
    }

    private fun showPage(destination: MobilePage) {
        val pairingOnly = trustedStore.current() == null
        val target = if (pairingOnly) MobilePage.PAIRING else destination
        if (pairingOnly) backStack.clear()
        if (page != target) {
            shareCard.clipboard.stop()
            currentFocus?.clearFocus()
            getSystemService(InputMethodManager::class.java)
                .hideSoftInputFromWindow(layout.root.windowToken, 0)
            if (page == MobilePage.PAIRING) connectCard.stopDiscovery()
        }
        page = target
        if (page == MobilePage.NOTIFICATIONS) notificationsCard.refresh()
        if (page == MobilePage.CONNECTION) connectionSettings.update()
        if (target == MobilePage.TRANSFERS && transfers.isReceiving) desktopFilesCard.refresh()
        layout.show(page, activeTab = backStack.firstOrNull()?.tab ?: page.tab, pairingOnly = pairingOnly)
        if (Build.VERSION.SDK_INT >= 33) updateBackCallback()
    }

    private fun openTransfers(receiving: Boolean) {
        if (page == MobilePage.TRANSFERS && receiving) desktopFilesCard.refresh()
        transfers.show(receiving)
        navigate(MobilePage.TRANSFERS)
        layout.showStatus("")
        layout.scrollToTop(MobilePage.TRANSFERS)
    }

    private fun goBack() {
        showPage(backStack.removeLastOrNull() ?: MobilePage.HOME)
    }

    @android.annotation.TargetApi(33)
    private fun updateBackCallback() {
        if (page == MobilePage.HOME || trustedStore.current() == null) {
            backCallback?.let(onBackInvokedDispatcher::unregisterOnBackInvokedCallback)
            backCallback = null
        } else if (backCallback == null) {
            backCallback = OnBackInvokedCallback(::goBack).also {
                onBackInvokedDispatcher.registerOnBackInvokedCallback(OnBackInvokedDispatcher.PRIORITY_DEFAULT, it)
            }
        }
    }

    // API 33+ gestures use updateBackCallback(). Older phones still need this fallback.
    @android.annotation.SuppressLint("GestureBackNavigation")
    @Deprecated("System back uses OnBackInvokedCallback on Android 13 and later")
    override fun onBackPressed() {
        if (page == MobilePage.HOME || trustedStore.current() == null) super.onBackPressed()
        else goBack()
    }

    override fun onSaveInstanceState(outState: Bundle) {
        super.onSaveInstanceState(outState)
        outState.putString("page", page.name)
        outState.putStringArrayList("backStack", ArrayList(backStack.map { it.name }))
        outState.putBoolean("receiving", transfers.isReceiving)
        outState.putString("draft", shareCard.draftText())
        outState.putBoolean("shareAfterPairing", shareAfterPairing)
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        setIntent(intent)
        readPairingLink(intent)
        readSharedIntent(intent)
        reviewIncomingFiles(intent)
    }

    private fun reviewIncomingFiles(intent: Intent) {
        if (intent.action == IncomingFileAlerts.REVIEW_FILES && trustedStore.current() != null)
            openTransfers(true)
    }

    @Deprecated("Android Activity result callback is sufficient without an AndroidX dependency")
    override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?) {
        super.onActivityResult(requestCode, resultCode, data)
        if (requestCode == RequestCodes.SAVE_FOLDER && resultCode == RESULT_OK)
            desktopFilesCard.onSaveFolderChosen(data)
        if (requestCode == RequestCodes.PAIRING_SCAN) {
            val contents = ScanIntentResult.parseActivityResult(resultCode, data).contents ?: return
            connectCard.acceptScan(contents)
        }
    }

    private fun openPairingScanner() {
        if (!localNetworkReady()) return
        if (checkSelfPermission(Manifest.permission.CAMERA) != PackageManager.PERMISSION_GRANTED) {
            requestPermissions(arrayOf(Manifest.permission.CAMERA), RequestCodes.CAMERA_PERMISSION)
        } else launchPairingScanner()
    }

    @Suppress("DEPRECATION")
    private fun launchPairingScanner() {
        val scanner = ScanOptions()
            .setDesiredBarcodeFormats(ScanOptions.QR_CODE)
            .setPrompt("Scan the LinkDeck QR code on your PC")
            .setBeepEnabled(false)
            .setOrientationLocked(false)
        try {
            startActivityForResult(scanner.createScanIntent(this), RequestCodes.PAIRING_SCAN)
        } catch (_: RuntimeException) {
            connectCard.showManualEntry()
            showStatus("Could not open the camera. Enter the pairing code shown on your PC.")
        }
    }

    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        if (!hasFocus && ::shareCard.isInitialized) shareCard.clipboard.stop()
    }

    override fun onPause() {
        shareCard.clipboard.stop()
        super.onPause()
    }

    override fun onResume() {
        super.onResume()
        desktopFilesCard.updateAlerts()
        wallpaperCard.updateStatus()
        refreshPhoneDataControls()
        refreshConnection()
        if (autoConnectReady()) {
            try {
                startBackgroundConnection()
            } catch (_: RuntimeException) {
                showStatus("Background connection could not start; tap Keep connected")
            }
        }
        if (page == MobilePage.NOTIFICATIONS) notificationsCard.refresh()
        if (trustedStore.current() != null && trustedStore.autoConnectEnabled())
            requestPhoneDataSync()
    }

    override fun onRequestPermissionsResult(
        requestCode: Int, permissions: Array<out String>, grantResults: IntArray,
    ) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults)
        when (requestCode) {
            RequestCodes.FILE_ALERTS -> desktopFilesCard.onAlertPermissionResult()
            RequestCodes.CAMERA_PERMISSION -> {
                if (grantResults.firstOrNull() == PackageManager.PERMISSION_GRANTED) launchPairingScanner()
                else {
                    connectCard.showManualEntry()
                    showStatus("Camera access is off. Enter the pairing code instead.")
                }
            }
            RequestCodes.LOCAL_NETWORK -> {
                val granted = grantResults.firstOrNull() == PackageManager.PERMISSION_GRANTED
                if (!connectCard.completePermissionRequest(granted)) {
                    showStatus(if (granted) "Local-network permission granted. Retry the connection."
                        else "Allow local network access in Android settings to connect.")
                }
            }
            RequestCodes.MEDIA_PERMISSION -> {
                val library = PhoneMediaLibrary(this)
                if (library.hasAccess()) {
                    // The grant may cover a different set of photos than before.
                    synchronized(SelectedMediaCatalog.syncLock) {
                        SelectedMediaCatalog(this).clearLocalAccess()
                    }
                    library.enabled = true
                    showStatus("Syncing allowed photos to PC")
                    requestPhoneDataSync()
                } else showStatus("Photo access was not granted")
                refreshPhoneDataControls()
            }
            RequestCodes.WALLPAPER_PERMISSION -> wallpaperCard.updateStatus()
            RequestCodes.CONTACTS_PERMISSION -> {
                val people = PhonePeople(this)
                if (people.canReadContacts()) {
                    people.contactsEnabled = true
                    showStatus("Syncing contacts to PC")
                    requestPhoneDataSync()
                } else showStatus("Contact access was not granted")
                refreshPhoneDataControls()
            }
            RequestCodes.CALLS_PERMISSION -> {
                val people = PhonePeople(this)
                if (people.canReadCalls()) {
                    people.callsEnabled = true
                    showStatus("Syncing recent calls to PC")
                    requestPhoneDataSync()
                } else showStatus("Recent call access was not granted")
                refreshPhoneDataControls()
            }
        }
    }

    override fun onDestroy() {
        connectCard.stopDiscovery()
        if (Build.VERSION.SDK_INT >= 33)
            backCallback?.let(onBackInvokedDispatcher::unregisterOnBackInvokedCallback)
        desktopFilesCard.release()
        worker.shutdownNow()
        super.onDestroy()
    }

    override fun showStatus(message: String) {
        if (!isDestroyed) layout.showStatus(message)
    }

    override fun runInBackground(task: () -> Unit) {
        worker.execute(task)
    }

    override fun localNetworkReady(): Boolean {
        if (Build.VERSION.SDK_INT < 37) return true
        if (checkSelfPermission(LOCAL_NETWORK_PERMISSION) == PackageManager.PERMISSION_GRANTED)
            return true
        requestPermissions(arrayOf(LOCAL_NETWORK_PERMISSION), RequestCodes.LOCAL_NETWORK)
        showStatus("Local-network permission is needed to connect to your PC")
        return false
    }

    override fun startBackgroundConnection(reconnect: Boolean) {
        val service = Intent(this, DesktopConnectionService::class.java)
        if (reconnect) service.action = DesktopConnectionService.ACTION_RECONNECT
        startForegroundService(service)
    }

    override fun requestPhoneDataSync() {
        if (trustedStore.current() == null) return
        if (!trustedStore.autoConnectEnabled()) {
            showStatus("Turn on Keep connected to sync with your PC")
            return
        }
        try {
            startForegroundService(Intent(this, DesktopConnectionService::class.java)
                .setAction(DesktopConnectionService.ACTION_SYNC))
        } catch (_: RuntimeException) {
            showStatus("Open LinkDeck again when the PC is available to sync")
        }
    }

    override fun refreshPhoneDataControls() {
        photosCard.update()
        peopleCard.update()
    }

    private fun refreshConnection() {
        val paired = trustedStore.current() != null
        home.update(trustedStore.autoConnectEnabled())
        connectionSettings.update()
        connectCard.update(paired)
        if (!paired && page != MobilePage.PAIRING) showPage(MobilePage.PAIRING)
    }

    /** True when a paired desktop should be reconnected without asking. */
    private fun autoConnectReady(): Boolean =
        trustedStore.current() != null && trustedStore.autoConnectEnabled()
            && (Build.VERSION.SDK_INT < 37 || checkSelfPermission(LOCAL_NETWORK_PERMISSION)
                == PackageManager.PERMISSION_GRANTED)

    /** Shows text and files received through Android's Share sheet for review. */
    private fun readSharedIntent(intent: Intent, open: Boolean = true) {
        if (intent.action != Intent.ACTION_SEND && intent.action != Intent.ACTION_SEND_MULTIPLE) return
        val text = intent.getStringExtra(Intent.EXTRA_TEXT)
        val uris = sharedUris(intent)
        val clipCount = intent.clipData?.itemCount ?: 0
        val shared = uris.filter { it.scheme == "content" }.take(ShareCard.MAX_SHARED_ITEMS)
        if (open && (text != null || shared.isNotEmpty())) {
            shareAfterPairing = trustedStore.current() == null
            if (!shareAfterPairing) openTransfers(false)
        }
        if (open && text != null) {
            if (text.toByteArray(Charsets.UTF_8).size <= ShareCard.MAX_TEXT_BYTES) {
                shareCard.showSharedText(text)
                if (!shareAfterPairing) showStatus("Review the text, then tap Send to PC")
            } else showStatus("Shared text is too large")
        }
        if (shared.isNotEmpty()) {
            shareCard.offerSharedItems(shared, intent.type)
            if (open && (clipCount > ShareCard.MAX_SHARED_ITEMS || uris.size > ShareCard.MAX_SHARED_ITEMS))
                showStatus("Only the first 20 items can be sent at once")
        }
        if (open && shareAfterPairing) showStatus("Pair a PC to continue sharing")
    }

    /** Collects the distinct URIs of a share from its clip data and stream extra. */
    private fun sharedUris(intent: Intent): Set<Uri> {
        val uris = LinkedHashSet<Uri>()
        intent.clipData?.let { clip ->
            for (index in 0 until minOf(clip.itemCount, ShareCard.MAX_SHARED_ITEMS))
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
        return uris
    }

    /** Accepts a linkdeck://pair link and fills in its invitation. */
    private fun readPairingLink(intent: Intent) {
        if (intent.action != Intent.ACTION_VIEW || intent.data?.scheme != "linkdeck"
            || intent.data?.host != "pair") return
        navigate(MobilePage.PAIRING)
        layout.scrollToTop(MobilePage.PAIRING)
        try {
            val invitation = intent.dataString ?: return
            PairingCode.parse(invitation)
            connectCard.showInvitation(invitation)
            showStatus("Invitation loaded. Tap Pair with PC.")
        } catch (_: Exception) {
            showStatus("Invalid or expired invitation. Create a new one on your PC.")
        }
    }

    private companion object {
        const val LOCAL_NETWORK_PERMISSION = "android.permission.ACCESS_LOCAL_NETWORK"
    }
}
