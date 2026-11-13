package org.linkdeck.app.notifications

import android.app.Notification
import android.app.KeyguardManager
import android.app.RemoteInput
import android.content.Intent
import android.os.Build
import android.os.Bundle
import org.json.JSONArray
import org.json.JSONObject
import java.util.concurrent.atomic.AtomicBoolean
import android.content.Context
import android.graphics.Bitmap
import android.graphics.Canvas
import android.util.Base64
import android.util.LruCache
import android.os.Handler
import android.os.Looper
import android.service.notification.NotificationListenerService
import android.service.notification.StatusBarNotification
import java.util.UUID
import java.io.ByteArrayOutputStream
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
    val appIconPng: String = "",
    val actions: JSONArray = JSONArray(),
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

    fun executeAction(value: String): String {
        if (value.length > 8192) return "This notification action is unavailable."
        val request = runCatching { JSONObject(value) }.getOrNull() ?: return "Invalid notification action."
        val result = AtomicReference("Could not confirm the action. Check your phone before trying again.")
        val cancelled = AtomicBoolean(false)
        val latch = CountDownLatch(1)
        Handler(Looper.getMainLooper()).post {
            try {
                if (!cancelled.get()) result.set(listener?.execute(request) ?: "Allow notification access on your phone.")
            } finally { latch.countDown() }
        }
        if (!latch.await(5, TimeUnit.SECONDS)) cancelled.set(true)
        return result.get()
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
    private val appIcons = LruCache<String, String>(64)
    private data class ActionEntry(val id: String, val key: String, val postedAt: Long,
        val action: Notification.Action, val input: RemoteInput?)
    private val actionEntries = LinkedHashMap<String, List<ActionEntry>>()

    private fun actions(sbn: StatusBarNotification): JSONArray {
        val available = sbn.notification.actions.orEmpty().filter {
            it.actionIntent != null && !it.title.isNullOrBlank()
                && (it.remoteInputs.isNullOrEmpty() || it.remoteInputs.any { input -> input.allowFreeFormInput })
        }.take(3)
        val previous = actionEntries[sbn.key]
        val same = previous != null && previous.size == available.size && previous.zip(available).all { (old, action) ->
            old.postedAt == sbn.postTime && old.action.actionIntent == action.actionIntent
                && old.action.title.toString() == action.title.toString()
                && (Build.VERSION.SDK_INT < 31 || old.action.isAuthenticationRequired == action.isAuthenticationRequired)
                && old.input?.resultKey == action.remoteInputs?.firstOrNull { it.allowFreeFormInput }?.resultKey
        }
        val entries = if (same) previous!! else available.map { action ->
            ActionEntry(UUID.randomUUID().toString(), sbn.key, sbn.postTime, action,
                action.remoteInputs?.firstOrNull { it.allowFreeFormInput })
        }
        actionEntries[sbn.key] = entries
        while (actionEntries.size > 512) actionEntries.remove(actionEntries.keys.first())
        return JSONArray().apply { entries.forEach { put(JSONObject().put("id", it.id)
            .put("label", it.action.title.toString().take(80)).put("reply", it.input != null)) } }
    }

    internal fun execute(request: JSONObject): String {
        val key = request.optString("sourceKey")
        val id = request.optString("actionId")
        val text = request.optString("text")
        val entry = actionEntries[key]?.firstOrNull { it.id == id }
            ?: return "This notification has changed. Refresh and try again."
        val current = runCatching { activeNotifications?.firstOrNull { it.key == key } }.getOrNull()
            ?: return "This notification is no longer on your phone."
        if (!NotificationPreferences(this).isAllowed(current.packageName) || current.postTime != entry.postedAt)
            return "This notification is no longer available."
        // Refresh the token registry before sending so a replaced action cannot be reused.
        actions(current)
        if (actionEntries[key]?.none { it.id == id } != false) return "This notification has changed. Refresh and try again."
        if (Build.VERSION.SDK_INT >= 31 && entry.action.isAuthenticationRequired
            && getSystemService(KeyguardManager::class.java).isDeviceLocked)
            return "Unlock your phone to use this action."
        if (text.length > 2000 || (entry.input != null && text.isBlank()) || (entry.input == null && text.isNotEmpty()))
            return "Enter a reply before sending."
        return try {
            val intent = Intent().addFlags(Intent.FLAG_RECEIVER_FOREGROUND)
            entry.input?.let { input ->
                RemoteInput.addResultsToIntent(arrayOf(input), intent, Bundle().apply { putCharSequence(input.resultKey, text) })
                RemoteInput.setResultsSource(intent, RemoteInput.SOURCE_FREE_FORM_INPUT)
            }
            entry.action.actionIntent.send(this, 0, intent)
            ""
        } catch (_: Exception) { "This action couldn't run. Open the notification on your phone." }
    }

    private fun appIcon(sbn: StatusBarNotification): String {
        appIcons.get(sbn.packageName)?.let { return it }
        return try {
            val drawable = runCatching { packageManager.getApplicationIcon(sbn.packageName) }
                .getOrElse { sbn.notification.smallIcon.loadDrawable(this) } ?: return ""
            val bitmap = Bitmap.createBitmap(64, 64, Bitmap.Config.ARGB_8888)
            val bytes = try {
                drawable.setBounds(0, 0, 64, 64)
                drawable.draw(Canvas(bitmap))
                ByteArrayOutputStream().use { output ->
                    bitmap.compress(Bitmap.CompressFormat.PNG, 100, output)
                    output.toByteArray()
                }
            } finally {
                bitmap.recycle()
            }
            if (bytes.size > 16_384) return ""
            Base64.encodeToString(bytes, Base64.NO_WRAP).also { appIcons.put(sbn.packageName, it) }
        } catch (_: RuntimeException) {
            ""
        }
    }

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
        actionEntries.remove(sbn.key)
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
            title, body.take(2048), sbn.postTime, appIcon(sbn), actions(sbn))
    }
}
