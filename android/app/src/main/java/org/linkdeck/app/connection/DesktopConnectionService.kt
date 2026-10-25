package org.linkdeck.app.connection

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Intent
import android.content.pm.ServiceInfo
import android.graphics.drawable.Icon
import android.os.IBinder
import android.util.Log
import org.linkdeck.app.MainActivity
import org.linkdeck.app.notifications.NotificationBridge
import org.linkdeck.app.notifications.NotificationEvent
import org.linkdeck.app.pairing.PairingClient
import org.linkdeck.app.pairing.TrustedDesktopStore
import java.util.concurrent.Executors
import java.util.concurrent.atomic.AtomicBoolean
import javax.net.ssl.SSLSocket

/** User-visible connected-device service. The OS may still stop it on some phones. */
class DesktopConnectionService : Service() {
    private val running = AtomicBoolean(false)
    private val worker = Executors.newSingleThreadExecutor()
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
                client.openSession(desktop).use { connected ->
                    socket = connected
                    delaySeconds = 2
                    updateNotification("Connected to desktop")
                    NotificationBridge.captureSnapshot()?.let {
                        client.sendNotificationSnapshot(connected, it)
                    }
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
        super.onDestroy()
    }

    companion object {
        const val ACTION_STOP = "org.linkdeck.app.STOP_CONNECTION"
        private const val CHANNEL = "linkdeck-connection"
        private const val NOTIFICATION_ID = 1
    }
}
