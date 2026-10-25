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
import android.util.Log
import org.linkdeck.app.MainActivity
import org.linkdeck.app.discovery.DesktopDiscovery
import org.linkdeck.app.notifications.NotificationBridge
import org.linkdeck.app.notifications.NotificationEvent
import org.linkdeck.app.pairing.PairingClient
import org.linkdeck.app.pairing.SelectedMediaCatalog
import org.linkdeck.app.pairing.TrustedDesktop
import org.linkdeck.app.pairing.TrustedDesktopStore
import java.util.concurrent.Executors
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit
import java.util.concurrent.ConcurrentHashMap
import java.util.concurrent.atomic.AtomicBoolean
import javax.net.ssl.SSLSocket

/** User-visible connected-device service. The OS may still stop it on some phones. */
class DesktopConnectionService : Service() {
    private val running = AtomicBoolean(false)
    private val worker = Executors.newSingleThreadExecutor()
    private val importWorker = Executors.newSingleThreadExecutor()
    private val activeMediaRequests = ConcurrentHashMap.newKeySet<String>()
    @Volatile private var socket: SSLSocket? = null

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onCreate() {
        super.onCreate()
        val manager = getSystemService(NotificationManager::class.java)
        manager.createNotificationChannel(NotificationChannel(
            CHANNEL, "LinkDeck connection", NotificationManager.IMPORTANCE_LOW,
        ))
        startForeground(NOTIFICATION_ID, notification("Connecting to desktop"),
            ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE)
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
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
            socket?.close()
        }
        if (running.compareAndSet(false, true))
            worker.execute(::connectionLoop)
        return START_STICKY
    }

    private fun connectionLoop() {
        val client = PairingClient()
        val store = TrustedDesktopStore(this)
        var delaySeconds = 2L
        while (running.get()) {
            val desktop = store.current()
            if (desktop == null) {
                stopSelf()
                break
            }
            try {
                connectWithRediscovery(client, store, desktop).use { connected ->
                    socket = connected
                    delaySeconds = 2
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
                    var lastImportPoll = 0L
                    while (running.get()) {
                        val event = NotificationBridge.poll(20)
                        connected.soTimeout = 10_000
                        when (event) {
                            NotificationEvent.Resync -> NotificationBridge.captureSnapshot()?.let {
                                client.sendNotificationSnapshot(connected, it)
                            }
                            null -> client.ping(connected)
                            else -> client.sendNotificationEvent(connected, event)
                        }
                        val now = SystemClock.elapsedRealtime()
                        if (now - lastImportPoll >= 20_000) {
                            scheduleSelectedMediaImports(client, connected, desktop)
                            scheduleSelectedMediaPreviews(client, connected, desktop)
                            lastImportPoll = now
                        }
                    }
                }
            } catch (_: InterruptedException) {
                break
            } catch (failure: Exception) {
                if (running.get()) {
                    Log.w("LinkDeckConnection", "Desktop session ended: ${failure.javaClass.simpleName}")
                    updateNotification("Reconnecting to desktop")
                }
            } finally {
                socket = null
            }
            if (!running.get()) break
            try {
                Thread.sleep(delaySeconds * 1000)
            } catch (_: InterruptedException) {
                break
            }
            delaySeconds = (delaySeconds * 2).coerceAtMost(30)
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
                        val uri = catalog.uriForAsset(request.assetId)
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
                        } catch (_: Exception) {
                            reportMediaUnavailable(client, desktop, request.id,
                                purpose, "NOT_FOUND")
                            return@execute
                        }
                        client.sendDocument(this, desktop, document) { _, _ ->
                            check(running.get() && catalog.uriForAsset(request.assetId) == uri) {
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

    private fun connectWithRediscovery(client: PairingClient,
        store: TrustedDesktopStore, desktop: TrustedDesktop): SSLSocket {
        try {
            return client.openSession(desktop)
        } catch (originalFailure: Exception) {
            updateNotification("Looking for desktop on this network")
            val candidates = discoverCandidates()
            for (candidate in candidates.take(8)) {
                if (candidate.host == desktop.host && candidate.port == desktop.port)
                    continue
                val updated = desktop.copy(host = candidate.host, port = candidate.port)
                try {
                    val socket = client.openSession(updated)
                    if (!store.updateEndpoint(desktop, updated.host, updated.port)) {
                        socket.close()
                        throw IllegalStateException("Paired desktop changed during discovery")
                    }
                    return socket
                } catch (_: Exception) {
                    // DNS-SD only locates candidates. The pinned TLS handshake
                    // and hello determine whether one is the trusted desktop.
                }
            }
            throw originalFailure
        }
    }

    private fun discoverCandidates(): List<DesktopDiscovery.Candidate> {
        val found = mutableListOf<DesktopDiscovery.Candidate>()
        val firstResult = CountDownLatch(1)
        val mainHandler = Handler(Looper.getMainLooper())
        val browser = DesktopDiscovery(this) { candidates ->
            synchronized(found) {
                found.clear()
                found.addAll(candidates)
            }
            if (candidates.isNotEmpty()) firstResult.countDown()
        }
        try {
            mainHandler.post {
                try {
                    browser.start()
                } catch (failure: RuntimeException) {
                    Log.w("LinkDeckConnection", "Discovery unavailable: ${failure.javaClass.simpleName}")
                    firstResult.countDown()
                }
            }
            firstResult.await(6, TimeUnit.SECONDS)
            if (synchronized(found) { found.isNotEmpty() }) Thread.sleep(750)
            return synchronized(found) { found.toList() }
        } finally {
            mainHandler.post { browser.stop() }
        }
    }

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
            .setSmallIcon(android.R.drawable.stat_notify_sync)
            .setContentTitle("LinkDeck")
            .setContentText(message)
            .setContentIntent(openIntent)
            .setOngoing(true)
            .addAction(Notification.Action.Builder(
                Icon.createWithResource(this, android.R.drawable.ic_menu_close_clear_cancel),
                "Disconnect", stopIntent,
            ).build())
            .build()
    }

    override fun onDestroy() {
        running.set(false)
        socket?.close()
        worker.shutdownNow()
        importWorker.shutdownNow()
        super.onDestroy()
    }

    companion object {
        const val ACTION_STOP = "org.linkdeck.app.STOP_CONNECTION"
        const val ACTION_RECONNECT = "org.linkdeck.app.RECONNECT"
        private const val CHANNEL = "linkdeck-connection"
        private const val NOTIFICATION_ID = 1
    }
}
