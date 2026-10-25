package org.linkdeck.app.notifications

import android.app.Notification
import android.content.Context
import android.os.Handler
import android.os.Looper
import android.service.notification.NotificationListenerService
import android.service.notification.StatusBarNotification
import java.util.UUID
import java.util.concurrent.CountDownLatch
import java.util.concurrent.LinkedBlockingDeque
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicReference

data class PhoneNotification(
    val sourceKey: String,
    val packageName: String,
    val app: String,
    val title: String,
    val body: String,
    val postedAtMs: Long,
)

sealed interface NotificationEvent {
    data class Upsert(val notification: PhoneNotification,
        val id: String = UUID.randomUUID().toString()) : NotificationEvent
    data class Remove(val sourceKey: String,
        val id: String = UUID.randomUUID().toString()) : NotificationEvent
    data object Resync : NotificationEvent
    data object Clear : NotificationEvent
}

/** No notification content is written to Android preferences or logs. */
class NotificationPreferences(context: Context) {
    private val preferences = context.getSharedPreferences("notification-forwarding", Context.MODE_PRIVATE)

    var enabled: Boolean
        get() = preferences.getBoolean("enabled", false)
        set(value) {
            preferences.edit().putBoolean("enabled", value).apply()
            if (value) NotificationBridge.requestResync() else NotificationBridge.requestClear()
        }

    fun allowedPackages(): Set<String> =
        preferences.getStringSet("allowed", emptySet())?.toSet() ?: emptySet()

    fun observedPackages(): Set<String> =
        preferences.getStringSet("observed", emptySet())?.toSet() ?: emptySet()

    fun isAllowed(packageName: String): Boolean =
        enabled && packageName in allowedPackages()

    fun setAllowed(packageName: String, allowed: Boolean) {
        require(packageName.matches(Regex("[A-Za-z0-9_.]{1,256}")))
        val next = allowedPackages().toMutableSet()
        if (allowed) next.add(packageName) else next.remove(packageName)
        preferences.edit().putStringSet("allowed", next).apply()
        NotificationBridge.requestResync()
    }

    fun observe(packageName: String) {
        if (packageName.isEmpty() || packageName.length > 256) return
        val current = observedPackages()
        if (packageName in current || current.size >= 100) return
        preferences.edit().putStringSet("observed", current + packageName).apply()
    }
}

/** In-memory bounded outbox; a fresh active snapshot repairs process/network loss. */
object NotificationBridge {
    private val queue = LinkedBlockingDeque<NotificationEvent>(512)
    @Volatile private var listener: LinkDeckNotificationListener? = null

    fun connected(value: LinkDeckNotificationListener) {
        listener = value
        requestResync()
    }

    fun disconnected(value: LinkDeckNotificationListener) {
        if (listener === value) {
            listener = null
            requestClear()
        }
    }

    fun post(event: NotificationEvent) {
        if (!queue.offerLast(event)) {
            queue.clear()
            queue.offerLast(NotificationEvent.Resync)
        }
    }

    fun requestResync() = post(NotificationEvent.Resync)

    fun requestClear() {
        queue.clear()
        post(NotificationEvent.Clear)
    }

    fun poll(timeoutSeconds: Long): NotificationEvent? =
        queue.pollFirst(timeoutSeconds, TimeUnit.SECONDS)

    /** Returns null if access is unavailable; an empty list means a valid empty snapshot. */
    fun captureSnapshot(): List<PhoneNotification>? {
        if (listener == null) return null
        val result = AtomicReference<List<PhoneNotification>?>(null)
        val latch = CountDownLatch(1)
        Handler(Looper.getMainLooper()).post {
            try {
                val active = listener
                if (active != null) {
                    val preferences = NotificationPreferences(active)
                    val notifications = active.activeNotifications ?: emptyArray()
                    if (notifications.size <= 512) {
                        // Main-thread listener callbacks cannot interleave this capture.
                        queue.clear()
                        result.set(notifications.mapNotNull { active.read(it, preferences) })
                    }
                }
            } catch (_: RuntimeException) {
                // The listener can be detached by Android during the capture.
            } finally {
                latch.countDown()
            }
        }
        if (!latch.await(5, TimeUnit.SECONDS)) return null
        return result.get()
    }
}

class LinkDeckNotificationListener : NotificationListenerService() {
    override fun onListenerConnected() {
        super.onListenerConnected()
        NotificationBridge.connected(this)
    }

    override fun onListenerDisconnected() {
        NotificationBridge.disconnected(this)
        super.onListenerDisconnected()
    }

    override fun onDestroy() {
        NotificationBridge.disconnected(this)
        super.onDestroy()
    }

    override fun onNotificationPosted(sbn: StatusBarNotification) {
        if (sbn.packageName == packageName) return
        val preferences = NotificationPreferences(this)
        preferences.observe(sbn.packageName)
        read(sbn, preferences)?.let { NotificationBridge.post(NotificationEvent.Upsert(it)) }
    }

    override fun onNotificationRemoved(sbn: StatusBarNotification) {
        if (sbn.key.isNotEmpty() && sbn.key.length <= 512
            && NotificationPreferences(this).isAllowed(sbn.packageName))
            NotificationBridge.post(NotificationEvent.Remove(sbn.key))
    }

    internal fun read(sbn: StatusBarNotification,
        preferences: NotificationPreferences): PhoneNotification? {
        if (sbn.packageName == packageName || !preferences.isAllowed(sbn.packageName)
            || sbn.key.isEmpty() || sbn.key.length > 512) return null
        val appName = try {
            packageManager.getApplicationLabel(
                packageManager.getApplicationInfo(sbn.packageName, 0)).toString()
        } catch (_: Exception) {
            sbn.packageName
        }.take(120).ifEmpty { sbn.packageName.take(120) }
        val extras = sbn.notification.extras
        val title = extras?.getCharSequence(Notification.EXTRA_TITLE)?.toString()
            ?.take(512) ?: ""
        val body = extras?.getCharSequence(Notification.EXTRA_BIG_TEXT)?.toString()
            ?: extras?.getCharSequence(Notification.EXTRA_TEXT)?.toString() ?: ""
        return PhoneNotification(sbn.key, sbn.packageName, appName,
            title, body.take(2048), sbn.postTime)
    }
}
