package org.linkdeck.app.connection

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Intent
import android.content.pm.ServiceInfo
import android.graphics.drawable.Icon
import android.os.Handler
import android.os.IBinder
import android.os.Looper
import android.os.SystemClock
import android.database.ContentObserver
import android.provider.MediaStore
import android.provider.ContactsContract
import android.provider.CallLog
import java.util.UUID
import java.util.concurrent.atomic.AtomicInteger
import android.util.Log
import org.linkdeck.app.MainActivity
import org.linkdeck.app.R
import org.linkdeck.app.discovery.DesktopDiscovery
import org.linkdeck.app.notifications.NotificationBridge
import org.linkdeck.app.notifications.NotificationEvent
import org.linkdeck.app.pairing.DownloadQueue
import org.linkdeck.app.pairing.PairingClient
import org.linkdeck.app.pairing.PhoneMediaLibrary
import org.linkdeck.app.pairing.PhonePeople
import org.linkdeck.app.pairing.SelectedMediaCatalog
import org.linkdeck.app.pairing.TrustedDesktop
import org.linkdeck.app.pairing.TrustedDesktopStore
import java.util.concurrent.Executors
import java.util.concurrent.ConcurrentHashMap
import java.util.concurrent.atomic.AtomicBoolean
import javax.net.ssl.SSLSocket

/** User-visible connected-device service. The OS may still stop it on some phones. */
class DesktopConnectionService : Service() {
    private val running = AtomicBoolean(false)
    private val fileAlerts by lazy { IncomingFileAlerts(this) }
    private val phoneControls by lazy { PhoneControls(this) }
    private val worker = Executors.newSingleThreadExecutor()
    private val importWorker = Executors.newSingleThreadExecutor()
    private val syncWorker = Executors.newSingleThreadExecutor()
    private val controlWorker = Executors.newSingleThreadExecutor()
    private val connectionGeneration = AtomicInteger()
    // Stays set between retries so the reason is not replaced by "Reconnecting".
    @Volatile private var identityChanged = false
    @Suppress("PLATFORM_CLASS_MAPPED_TO_KOTLIN")
    private val retryWake = Object()
    private val reconnectRequests = AtomicInteger()
    @Volatile private var controlSocket: SSLSocket? = null
    @Volatile private var syncError = ""
    @Volatile private var syncVersion = ""
    private val changesHandler = Handler(Looper.getMainLooper())
    private val syncChanges = Runnable {
        if (running.get()) TrustedDesktopStore(this).current()?.let { schedulePhoneDataSync(it, false) }
    }
    private val changes = object : ContentObserver(changesHandler) {
        override fun onChange(selfChange: Boolean) {
            changesHandler.removeCallbacks(syncChanges)
            changesHandler.postDelayed(syncChanges, 1500)
        }
    }
    private val activeMediaRequests = ConcurrentHashMap.newKeySet<String>()
    private val syncActive = AtomicBoolean(false)
    private val syncRequested = AtomicBoolean(false)
    private val forceMediaSync = AtomicBoolean(false)
    private var lastMediaToken: String? = null
    @Volatile private var socket: SSLSocket? = null

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onCreate() {
        super.onCreate()
        for (uri in listOf(MediaStore.Images.Media.EXTERNAL_CONTENT_URI, MediaStore.Video.Media.EXTERNAL_CONTENT_URI,
            ContactsContract.Contacts.CONTENT_URI, CallLog.Calls.CONTENT_URI)) {
            runCatching { contentResolver.registerContentObserver(uri, true, changes) }
        }
        val manager = getSystemService(NotificationManager::class.java)
        manager.createNotificationChannel(NotificationChannel(
            CHANNEL, "LinkDeck connection", NotificationManager.IMPORTANCE_LOW,
        ))
        startForeground(NOTIFICATION_ID, notification("Connecting to desktop"),
            ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE)
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        if (intent?.action == ACTION_STOP_RING) {
            phoneControls.stopRinging()
            if (!running.get()) { stopSelf(); return START_NOT_STICKY }
            updateNotification("Connected to desktop")
            return START_STICKY
        }
        if (intent?.action == ACTION_STOP) {
            TrustedDesktopStore(this).setAutoConnectEnabled(false)
            stopSelf()
            return START_NOT_STICKY
        }
        if (intent?.action == ACTION_RECONNECT) {
            if (!TrustedDesktopStore(this).autoConnectEnabled()) {
                stopSelf()
                return START_NOT_STICKY
            }
            identityChanged = false
            val previousSocket = synchronized(retryWake) {
                val previous = socket
                reconnectRequests.incrementAndGet()
                retryWake.notifyAll()
                previous
            }
            session.publish(TrustedDesktopStore(this).current(), ConnectionState.CONNECTING)
            closeInBackground(previousSocket)
        }
        if (intent?.action == ACTION_SYNC && running.get()) {
            TrustedDesktopStore(this).current()?.let(::schedulePhoneDataSync)
        }
        if (running.compareAndSet(false, true)) {
            session.publish(TrustedDesktopStore(this).current(), ConnectionState.CONNECTING)
            worker.execute(::connectionLoop)
        }
        return START_STICKY
    }

    private fun reportSession(request: Int, desktop: TrustedDesktop, state: ConnectionState) {
        changesHandler.post {
            if (running.get() && request == reconnectRequests.get()) session.publish(desktop, state)
        }
    }

    private fun connectionLoop() {
        val client = PairingClient()
        val store = TrustedDesktopStore(this)
        var delaySeconds = 2L
        while (running.get()) {
            val reconnectRequest = reconnectRequests.get()
            val desktop = store.current()
            if (desktop == null) {
                stopSelf()
                break
            }
            try {
                connectWithRediscovery(client, store, desktop).use { connected ->
                    socket = connected
                    if (reconnectRequests.get() != reconnectRequest) return@use
                    val activeDesktop = store.current() ?: return@use
                    if (activeDesktop.deviceId != desktop.deviceId
                        || activeDesktop.certificateSha256 != desktop.certificateSha256) return@use
                    val generation = connectionGeneration.incrementAndGet()
                    controlWorker.execute { controlLoop(activeDesktop, generation) }
                    delaySeconds = 2
                    identityChanged = false
                    reportSession(reconnectRequest, activeDesktop, ConnectionState.CONNECTED)
                    updateNotification("Connected to desktop")
                    synchronized(SelectedMediaCatalog.syncLock) {
                        val catalog = SelectedMediaCatalog(this)
                        if (catalog.pendingDesktopClear()) {
                            client.clearSelectedMedia(connected)
                            catalog.markDesktopCleared()
                        }
                    }
                    NotificationBridge.captureSnapshot()?.let {
                        client.sendNotificationSnapshot(connected, it)
                    }
                    schedulePhoneDataSync(activeDesktop)
                    val downloads = DownloadQueue.get(this)
                    val canReceiveFiles = client.supportsDesktopFiles(connected)
                    var nextFileCheck = 0L
                    var lastImportPoll = 0L
                    var lastControlPoll = 0L
                    var lastDataSync = SystemClock.elapsedRealtime()
                    while (running.get()) {
                        val event = NotificationBridge.poll(1)
                        connected.soTimeout = 10_000
                        when (event) {
                            NotificationEvent.Resync -> NotificationBridge.captureSnapshot()?.let {
                                client.sendNotificationSnapshot(connected, it)
                            }
                            null -> Unit
                            else -> client.sendNotificationEvent(connected, event)
                        }
                        val now = SystemClock.elapsedRealtime()
                        if (canReceiveFiles && now >= nextFileCheck) {
                            nextFileCheck = now + 10_000
                            val approved = downloads.pending(activeDesktop)
                            if (fileAlerts.enabled() || approved.isNotEmpty()) {
                                val files = client.fetchDesktopFiles(connected)
                                if (running.get() && reconnectRequests.get() == reconnectRequest
                                    && store.current() == activeDesktop) {
                                    downloads.reconcile(activeDesktop, files)
                                    fileAlerts.update(activeDesktop.deviceId,
                                        files.filterNot { file -> approved.any { it.file == file } })
                                }
                            }
                        }
                        if (now - lastControlPoll >= 20_000) {
                            client.ping(connected)
                            lastControlPoll = now
                        }
                        if (now - lastImportPoll >= 1_000) {
                            scheduleSelectedMediaImports(client, connected, activeDesktop)
                            scheduleSelectedMediaPreviews(client, connected, activeDesktop)
                            lastImportPoll = now
                        }
                        if (now - lastDataSync >= 120_000) {
                            if (!syncActive.get()) schedulePhoneDataSync(activeDesktop, false)
                            lastDataSync = now
                        }
                    }
                }
            } catch (_: InterruptedException) {
                break
            } catch (failure: Exception) {
                if (running.get() && reconnectRequests.get() == reconnectRequest) {
                    Log.w("LinkDeckConnection", "Desktop session ended: ${describe(failure)}")
                    if (failure is DesktopIdentityChangedException) {
                        // Retrying cannot fix a changed identity, so say so and slow down.
                        identityChanged = true
                        delaySeconds = 30
                    }
                    reportSession(reconnectRequest, desktop, if (identityChanged)
                        ConnectionState.IDENTITY_CHANGED else ConnectionState.RECONNECTING)
                    updateNotification(if (identityChanged)
                        PairingClient.IDENTITY_CHANGED_MESSAGE else "Reconnecting to desktop")
                }
            } finally {
                connectionGeneration.incrementAndGet()
                runCatching { controlSocket?.close() }
                socket = null
            }
            if (!running.get()) break
            try {
                // A reconnect request, such as a fresh pairing, ends the wait early.
                synchronized(retryWake) {
                    if (reconnectRequests.get() == reconnectRequest)
                        retryWake.wait(delaySeconds * 1000)
                }
            } catch (_: InterruptedException) {
                break
            }
            delaySeconds = when {
                reconnectRequests.get() != reconnectRequest -> 2
                identityChanged -> 30
                else -> (delaySeconds * 2).coerceAtMost(8)
            }
        }
    }

    // Keep presence and user commands responsive while notifications or photos sync.
    private fun controlLoop(desktop: TrustedDesktop, generation: Int) {
        val client = PairingClient()
        while (running.get() && connectionGeneration.get() == generation) {
            try {
                client.openSession(desktop, controls = true).use { connected ->
                    controlSocket = connected
                    while (running.get() && connectionGeneration.get() == generation) {
                        connected.soTimeout = 10_000
                        val status = phoneControls.status().put("syncing", syncActive.get())
                            .put("syncError", syncError).put("syncVersion", syncVersion)
                        val commands = client.phoneStatus(connected, status)
                        for (index in 0 until commands.length()) {
                            val command = commands.getJSONObject(index)
                            val error = when (command.getString("action")) {
                                "sync" -> { schedulePhoneDataSync(desktop, false); NotificationBridge.requestResync(); "" }
                                "notification" -> NotificationBridge.executeAction(command.getString("value"))
                                else -> phoneControls.execute(command)
                            }
                            client.phoneControlResult(connected, command.getString("id"), error)
                        }
                        Thread.sleep(1000)
                    }
                }
            } catch (_: InterruptedException) { return }
            catch (_: Exception) {
                if (running.get() && connectionGeneration.get() == generation) {
                    try { Thread.sleep(2000) } catch (_: InterruptedException) { return }
                }
            } finally { controlSocket = null }
        }
    }

    private fun schedulePhoneDataSync(desktop: TrustedDesktop,
        forceMedia: Boolean = true) {
        syncRequested.set(true)
        if (forceMedia) forceMediaSync.set(true)
        if (!syncActive.compareAndSet(false, true)) return
        syncWorker.execute {
            try {
                while (running.get() && syncRequested.getAndSet(false)) {
                    val mediaForced = forceMediaSync.getAndSet(false)
                    syncError = ""
                    try {
                        PairingClient().openSession(desktop).use { connected ->
                            val client = PairingClient()
                            val people = PhonePeople(this)
                            try {
                                if (people.contactsEnabled && people.canReadContacts())
                                    client.syncContacts(connected, people.contacts()) {
                                        people.contactsEnabled && people.canReadContacts()
                                    }
                                else client.clearContacts(connected)
                            } catch (failure: Exception) {
                                syncError = "Some contacts could not sync. Check Contacts access on your phone."
                                Log.w("LinkDeckConnection", "Contact sync failed", failure)
                            }
                            try {
                                client.syncRecentCalls(connected,
                                    if (people.callsEnabled && people.canReadCalls())
                                        people.recentCalls() else emptyList())
                            } catch (failure: Exception) {
                                syncError = "Recent calls could not sync. Check call history access on your phone."
                                Log.w("LinkDeckConnection", "Recent call sync failed", failure)
                            }

                            val library = PhoneMediaLibrary(this)
                            val mediaToken = library.changeToken()
                            if ((mediaForced || mediaToken != lastMediaToken)
                                && library.enabled && library.hasAccess()) {
                                synchronized(SelectedMediaCatalog.syncLock) {
                                    val oldSelections = SelectedMediaCatalog(this)
                                    if (oldSelections.pendingDesktopClear()) {
                                        client.clearSelectedMedia(connected)
                                        oldSelections.markDesktopCleared()
                                    }
                                }
                                val snapshotId = client.beginMediaSnapshot(connected)
                                val thumbnails = SelectedMediaCatalog(this)
                                library.forEachAccessibleItem { item ->
                                    check(running.get() && library.enabled && library.hasAccess())
                                    client.uploadSelectedMedia(connected, item,
                                        thumbnails.thumbnailJpeg(item.uri, 320))
                                }
                                client.endMediaSnapshot(connected, snapshotId)
                                lastMediaToken = mediaToken
                            } else if (mediaForced || mediaToken != lastMediaToken) {
                                client.clearSelectedMedia(connected)
                                lastMediaToken = mediaToken
                            }
                        }
                    } catch (failure: Exception) {
                        syncError = "Sync was interrupted. Check the connection and try again."
                        Log.w("LinkDeckConnection", "Phone data sync failed", failure)
                    } finally { syncVersion = UUID.randomUUID().toString() }
                }
            } finally {
                syncActive.set(false)
                if (running.get() && syncRequested.get()) schedulePhoneDataSync(desktop)
            }
        }
    }

    private fun scheduleSelectedMediaImports(client: PairingClient,
        connected: SSLSocket, desktop: TrustedDesktop) {
        scheduleSelectedMediaRequests(client.selectedMediaImportRequests(connected),
            client, desktop, "photo")
    }

    private fun scheduleSelectedMediaPreviews(client: PairingClient,
        connected: SSLSocket, desktop: TrustedDesktop) {
        scheduleSelectedMediaRequests(client.selectedMediaPreviewRequests(connected),
            client, desktop, "preview")
    }

    private fun scheduleSelectedMediaRequests(requests: List<PairingClient.SelectedMediaRequest>,
        client: PairingClient, desktop: TrustedDesktop, purpose: String) {
        for (request in requests) {
            if (!activeMediaRequests.add(request.id)) continue
            try {
                importWorker.execute {
                    try {
                        val catalog = SelectedMediaCatalog(this)
                        val uri = PhoneMediaLibrary(this).uriForAsset(request.assetId)
                            ?: catalog.uriForAsset(request.assetId)
                        if (uri == null) {
                            reportMediaUnavailable(client, desktop, request.id,
                                purpose, "PERMISSION_DENIED")
                            return@execute
                        }
                        val document = try {
                            client.prepareDocument(this, uri, purpose)
                                .copy(id = request.id, assetId = request.assetId)
                        } catch (_: PairingClient.PreviewTooLargeException) {
                            reportMediaUnavailable(client, desktop, request.id,
                                purpose, "SIZE_LIMIT")
                            return@execute
                        } catch (_: SecurityException) {
                            reportMediaUnavailable(client, desktop, request.id,
                                purpose, "PERMISSION_DENIED")
                            return@execute
                        } catch (_: Exception) {
                            reportMediaUnavailable(client, desktop, request.id,
                                purpose, "NOT_FOUND")
                            return@execute
                        }
                        client.sendDocument(this, desktop, document) { _, _ ->
                            check(running.get() && (PhoneMediaLibrary(this)
                                .uriForAsset(request.assetId) == uri
                                || catalog.uriForAsset(request.assetId) == uri)) {
                                "Selected media access ended"
                            }
                        }
                    } catch (failure: Exception) {
                        Log.w("LinkDeckConnection",
                            "Selected media request ended: ${failure.javaClass.simpleName}")
                    } finally {
                        activeMediaRequests.remove(request.id)
                    }
                }
            } catch (_: RuntimeException) {
                activeMediaRequests.remove(request.id)
            }
        }
    }

    private fun reportMediaUnavailable(client: PairingClient,
        desktop: TrustedDesktop, requestId: String, purpose: String, code: String) {
        if (purpose == "preview")
            client.reportSelectedMediaPreviewUnavailable(desktop, requestId, code)
        else
            client.reportSelectedMediaUnavailable(desktop, requestId, code)
    }

    /** Raised when every reachable desktop presents a certificate other than the pinned one. */
    private class DesktopIdentityChangedException(cause: Throwable) :
        Exception(PairingClient.IDENTITY_CHANGED_MESSAGE, cause)

    private fun connectWithRediscovery(client: PairingClient,
        store: TrustedDesktopStore, desktop: TrustedDesktop): SSLSocket {
        // An address from an earlier network only times out, so look for the
        // desktop first and keep the saved address as the fallback.
        val savedIsLocal = LocalNetworks.contains(desktop.host)
        var savedFailure: Exception? = null
        if (savedIsLocal) {
            try {
                return client.openSession(desktop)
            } catch (failure: Exception) {
                Log.w("LinkDeckConnection",
                    "Saved desktop address failed: ${describe(failure)}")
                savedFailure = failure
            }
        } else {
            Log.i("LinkDeckConnection",
                "Saved desktop address is not on a local network; discovering first")
        }
        if (!identityChanged) updateNotification("Looking for desktop on this network")
        val candidates = DesktopDiscovery.findNearby(this)
        for (candidate in candidates.take(8)) {
            if (savedIsLocal && candidate.host == desktop.host && candidate.port == desktop.port)
                continue
            val updated = desktop.copy(host = candidate.host, port = candidate.port)
            try {
                val socket = client.openSession(updated)
                if (!store.updateEndpoint(desktop, updated.host, updated.port)) {
                    socket.close()
                    throw IllegalStateException("Paired desktop changed during discovery")
                }
                return socket
            } catch (failure: Exception) {
                // DNS-SD only locates candidates. The pinned TLS handshake
                // and hello determine whether one is the trusted desktop.
                Log.w("LinkDeckConnection",
                    "Discovered desktop rejected: ${describe(failure)}")
            }
        }
        // A route to the saved address can exist even when it is outside a directly attached subnet.
        val failure = savedFailure ?: try {
            return client.openSession(desktop)
        } catch (failure: Exception) {
            failure
        }
        if (PairingClient.isIdentityMismatch(failure)) throw DesktopIdentityChangedException(failure)
        throw failure
    }

    /** Class names and fixed messages only: addresses stay out of the log. */
    private fun describe(failure: Throwable): String =
        if (PairingClient.isIdentityMismatch(failure)) "certificate pin mismatch"
        else generateSequence(failure) { it.cause }.take(4)
            .joinToString(" <- ") { it.javaClass.simpleName }

    private fun updateNotification(message: String) {
        getSystemService(NotificationManager::class.java)
            .notify(NOTIFICATION_ID, notification(message))
    }

    private fun notification(message: String): Notification {
        val openIntent = PendingIntent.getActivity(this, 0,
            Intent(this, MainActivity::class.java), PendingIntent.FLAG_IMMUTABLE)
        val stopIntent = PendingIntent.getService(this, 1,
            Intent(this, DesktopConnectionService::class.java).setAction(ACTION_STOP),
            PendingIntent.FLAG_IMMUTABLE)
        return Notification.Builder(this, CHANNEL)
            .setSmallIcon(R.drawable.ic_linkdeck_status)
            .setContentTitle("LinkDeck")
            .setContentText(message)
            .setContentIntent(openIntent)
            .setOngoing(true)
            .addAction(Notification.Action.Builder(null, "Stop ringing", PendingIntent.getService(
                this, 2, Intent(this, DesktopConnectionService::class.java).setAction(ACTION_STOP_RING),
                PendingIntent.FLAG_IMMUTABLE)).build())
            .addAction(Notification.Action.Builder(
                Icon.createWithResource(this, android.R.drawable.ic_menu_close_clear_cancel),
                "Disconnect", stopIntent,
            ).build())
            .build()
    }

    override fun onDestroy() {
        phoneControls.stopRinging()
        changesHandler.removeCallbacksAndMessages(null)
        contentResolver.unregisterContentObserver(changes)
        running.set(false)
        session.publish(null, ConnectionState.STOPPED)
        fileAlerts.stop()
        connectionGeneration.incrementAndGet()
        closeInBackground(socket, controlSocket)
        controlWorker.shutdownNow()
        worker.shutdownNow()
        importWorker.shutdownNow()
        syncWorker.shutdownNow()
        super.onDestroy()
    }

    private fun closeInBackground(vararg connections: SSLSocket?) {
        val open = connections.filterNotNull()
        if (open.isEmpty()) return
        // Closing TLS can write a close-notify record.
        kotlin.concurrent.thread(name = "LinkDeck socket cleanup", isDaemon = true) {
            open.forEach { runCatching { it.close() } }
        }
    }

    companion object {
        internal val session = DesktopSession()
        const val ACTION_STOP_RING = "org.linkdeck.app.STOP_RING"
        const val ACTION_STOP = "org.linkdeck.app.STOP_CONNECTION"
        const val ACTION_RECONNECT = "org.linkdeck.app.RECONNECT"
        const val ACTION_SYNC = "org.linkdeck.app.SYNC_PHONE_DATA"
        private const val CHANNEL = "linkdeck-connection"
        private const val NOTIFICATION_ID = 1
    }
}
