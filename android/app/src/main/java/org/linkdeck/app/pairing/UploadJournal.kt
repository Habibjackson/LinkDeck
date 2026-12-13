package org.linkdeck.app.pairing

import android.content.Context
import java.security.MessageDigest
import java.util.UUID

/** Store an opaque lookup key and transfer UUID, never the source URI or a private copy. */
internal class UploadJournal(context: Context) {
    private val entries = context.getSharedPreferences("interrupted-uploads", Context.MODE_PRIVATE)

    fun hasPending(): Boolean = entries.all.isNotEmpty()

    fun clear() = synchronized(lock) { entries.edit().clear().apply() }

    fun <T> send(desktop: TrustedDesktop, source: PairingClient.PreparedDocument,
        action: (PairingClient.PreparedDocument) -> T): T {
        val key = key(desktop, source.fileName, source.size, source.sha256, source.purpose)
        val id = synchronized(lock) {
            check(key !in running) { "This file is already being sent" }
            val existing = entries.getString(key, null)
            if (existing == null) {
                val editor = entries.edit()
                val all = entries.all
                if (all.size >= 64) {
                    val oldest = all.filterKeys { it !in running }.minByOrNull {
                        it.value.toString().substringBefore(':').toLongOrNull() ?: 0L
                    }
                    checkNotNull(oldest) { "Wait for a transfer to finish" }
                    editor.remove(oldest.key)
                }
                check(editor.putString(key, "${System.currentTimeMillis()}:${source.id}").commit()) {
                    "Could not remember this transfer"
                }
            }
            val transferId = UUID.fromString(existing?.substringAfter(':') ?: source.id).toString()
            running.add(key)
            transferId
        }
        try {
            val result = action(source.copy(id = id))
            entries.edit().remove(key).apply()
            return result
        } catch (rejected: PairingClient.OfferRejected) {
            // An already completed or explicitly declined offer is no longer resumable.
            entries.edit().remove(key).apply()
            throw rejected
        } finally {
            synchronized(lock) { running.remove(key) }
        }
    }

    companion object {
        private val lock = Any()
        private val running = mutableSetOf<String>()

        internal fun key(desktop: TrustedDesktop, name: String, size: Long, hash: String,
            purpose: String): String {
            val identity = listOf(desktop.deviceId, desktop.certificateSha256, name,
                size.toString(), hash, purpose).joinToString("\u0000")
            return MessageDigest.getInstance("SHA-256").digest(identity.toByteArray())
                .joinToString("") { "%02x".format(it) }
        }
    }
}
