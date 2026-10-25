package org.linkdeck.app.pairing

import android.content.Context
import android.net.Uri
import android.provider.OpenableColumns
import android.provider.MediaStore
import org.json.JSONObject
import org.json.JSONArray
import org.linkdeck.app.protocol.EnvelopeCodec
import org.linkdeck.app.protocol.FrameDecoder
import org.linkdeck.app.notifications.NotificationEvent
import org.linkdeck.app.notifications.PhoneNotification
import java.net.InetSocketAddress
import java.net.Socket
import java.security.MessageDigest
import java.security.SecureRandom
import java.security.cert.X509Certificate
import java.util.Base64
import java.util.UUID
import java.time.Instant
import java.time.LocalDate
import java.time.ZoneId
import javax.net.ssl.SSLContext
import javax.net.ssl.SSLSocket
import javax.net.ssl.X509TrustManager

/** Blocking local-network TLS exchange; invoke only from a worker thread. */
class PairingClient {
    data class DesktopShare(val id: String, val kind: String, val text: String)

    fun fetchDesktopShares(desktop: TrustedDesktop): List<DesktopShare> {
        return openSession(desktop).use { socket ->
            val items = request(socket, "share.outgoing.list", JSONObject())
                .body.getJSONArray("items")
            require(items.length() <= 2)
            (0 until items.length()).map { index ->
                val item = items.getJSONObject(index)
                val id = UUID.fromString(item.getString("id")).toString()
                val kind = item.getString("kind")
                val text = item.getString("text")
                require(kind == "text" || kind == "url")
                require(text.isNotEmpty() && text.toByteArray(Charsets.UTF_8).size <= 16384)
                DesktopShare(id, kind, text)
            }
        }
    }

    fun acknowledgeDesktopShare(desktop: TrustedDesktop, itemId: String) {
        openSession(desktop).use { socket ->
            request(socket, "share.outgoing.ack",
                JSONObject().put("itemId", UUID.fromString(itemId).toString()))
        }
    }

    data class PreparedDocument(
        val id: String,
        val uri: Uri,
        val fileName: String,
        val size: Long,
        val sha256: String,
        val purpose: String = "file",
        val captureDate: String = "",
    )

    fun prepareDocument(context: Context, uri: Uri, purpose: String = "file"): PreparedDocument {
        require(purpose == "file" || purpose == "photo")
        val resolver = context.contentResolver
        var fileName = "shared-file"
        resolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)?.use {
            if (it.moveToFirst())
                fileName = it.getString(0) ?: fileName
        }
        fileName = fileName.replace(Regex("[\\\\/\\p{Cntrl}]"), "_")
            .trim().ifEmpty { "shared-file" }
        while (fileName.toByteArray(Charsets.UTF_8).size > 240)
            fileName = fileName.dropLast(1)
        require(fileName != "." && fileName != "..")
        val digest = MessageDigest.getInstance("SHA-256")
        var size = 0L
        resolver.openInputStream(uri)?.use { source ->
            val buffer = ByteArray(1024 * 1024)
            while (true) {
                val count = source.read(buffer)
                if (count < 0) break
                if (count == 0) continue
                size += count
                require(size <= 100_000_000_000L) { "File exceeds the transfer limit" }
                digest.update(buffer, 0, count)
            }
        } ?: error("Cannot read the selected document")
        val hash = digest.digest().joinToString("") { "%02x".format(it) }
        val captureDate = if (purpose == "photo") {
            val dateTaken = try {
                resolver.query(uri, arrayOf(MediaStore.MediaColumns.DATE_TAKEN),
                    null, null, null)?.use { cursor ->
                    if (cursor.moveToFirst() && !cursor.isNull(0)) cursor.getLong(0) else null
                }
            } catch (_: IllegalArgumentException) {
                null
            } catch (_: SecurityException) {
                null
            }
            val today = LocalDate.now()
            val observed = dateTaken?.takeIf { it > 0 }?.let {
                Instant.ofEpochMilli(it).atZone(ZoneId.systemDefault()).toLocalDate()
            }
            (observed?.takeIf { it.year >= 2000 && !it.isAfter(today.plusDays(1)) }
                ?: today).toString()
        } else ""
        return PreparedDocument(UUID.randomUUID().toString(), uri, fileName, size, hash,
            purpose, captureDate)
    }

    fun sendDocument(context: Context, desktop: TrustedDesktop,
        document: PreparedDocument, onProgress: (Long, Long) -> Unit): String {
        return openSession(desktop).use { socket ->
            socket.soTimeout = 130_000 // Time for explicit desktop approval.
            val accepted = request(socket, "transfer.offer", JSONObject()
                .put("transferId", document.id)
                .put("fileName", document.fileName)
                .put("size", document.size)
                .put("sha256", document.sha256)
                .put("purpose", document.purpose)
                .put("captureDate", document.captureDate))
            val offset = accepted.body.getLong("offset")
            require(offset in 0..document.size) { "Invalid desktop resume offset" }
            context.contentResolver.openInputStream(document.uri)?.use { source ->
                val buffer = ByteArray(1024 * 1024)
                var position = 0L
                while (position < offset) {
                    val count = source.read(buffer, 0, minOf(buffer.size.toLong(),
                        offset - position).toInt())
                    require(count > 0) { "Selected document changed before resume" }
                    position += count
                }
                onProgress(position, document.size)
                while (position < document.size) {
                    val count = source.read(buffer, 0, minOf(buffer.size.toLong(),
                        document.size - position).toInt())
                    require(count > 0) { "Selected document changed during transfer" }
                    socket.outputStream.write(buffer, 0, count)
                    position += count
                    onProgress(position, document.size)
                }
                require(source.read() < 0) { "Selected document size changed" }
                socket.outputStream.flush()
            } ?: error("Cannot reopen the selected document")
            socket.soTimeout = 30_000
            request(socket, "transfer.finish", JSONObject().put("transferId", document.id))
                .body.getString("savedName")
        }
    }
    fun enroll(code: PairingCode, phoneName: String, onWaitingApproval: () -> Unit): TrustedDesktop {
        val name = phoneName.take(80).ifBlank { "Android phone" }
        return connect(code.host, code.port, code.certificateSha256).use { socket ->
            socket.soTimeout = 130_000
            val id = UUID.randomUUID().toString()
            send(socket, EnvelopeCodec.Envelope(
                kind = "request", id = id, operation = "pair.begin",
                body = JSONObject()
                    .put("token", Base64.getUrlEncoder().withoutPadding().encodeToString(code.token))
                    .put("name", name)
                    .put("platform", "android"),
            ))
            onWaitingApproval()
            val reply = read(socket)
            require(reply.requestId == id) { "Pairing response did not match the request" }
            if (reply.kind == "error")
                throw IllegalStateException(reply.body.optString("message", "Pairing declined"))
            require(reply.kind == "response") { "Unexpected pairing response" }
            val deviceId = UUID.fromString(reply.body.getString("deviceId")).toString()
            val trusted = TrustedDesktop(deviceId, code.host, code.port, code.certificateSha256)
            sendHello(socket, deviceId)
            trusted
        }
    }

    fun checkConnection(desktop: TrustedDesktop) {
        openSession(desktop).use { ping(it) }
    }

    fun openSession(desktop: TrustedDesktop): SSLSocket {
        val socket = connect(desktop.host, desktop.port, desktop.certificateSha256)
        try {
            socket.soTimeout = 10_000
            sendHello(socket, desktop.deviceId)
            return socket
        } catch (failure: Exception) {
            socket.close()
            throw failure
        }
    }

    fun ping(socket: SSLSocket) {
        val id = UUID.randomUUID().toString()
        send(socket, EnvelopeCodec.Envelope(kind = "request", id = id,
            operation = "session.ping"))
        val reply = read(socket)
        require(reply.kind == "response" && reply.requestId == id) {
            "Desktop did not acknowledge the connection"
        }
    }

    fun shareText(desktop: TrustedDesktop, value: String, kind: String) {
        require(kind == "text" || kind == "url")
        require(value.isNotEmpty() && value.toByteArray(Charsets.UTF_8).size <= 16384)
        openSession(desktop).use { socket ->
            val id = UUID.randomUUID().toString()
            send(socket, EnvelopeCodec.Envelope(kind = "request", id = id,
                operation = "share.text",
                body = JSONObject().put("contentType", kind).put("text", value)))
            val reply = read(socket)
            if (reply.kind == "error")
                throw IllegalStateException(reply.body.optString("message", "Share was declined"))
            require(reply.kind == "response" && reply.requestId == id
                && reply.body.getString("itemId") == id) {
                "Desktop did not acknowledge the shared content"
            }
        }
    }

    fun sendNotificationSnapshot(socket: SSLSocket, notifications: List<PhoneNotification>) {
        require(notifications.size <= 512)
        val snapshotId = request(socket, "notification.snapshot.begin", JSONObject())
            .body.getString("snapshotId")
        for (notification in notifications)
            sendNotificationUpsert(socket, notification)
        request(socket, "notification.snapshot.end",
            JSONObject().put("snapshotId", snapshotId))
    }

    fun sendNotificationEvent(socket: SSLSocket, event: NotificationEvent) {
        when (event) {
            is NotificationEvent.Upsert -> sendNotificationUpsert(socket, event.notification,
                event.id)
            is NotificationEvent.Remove -> request(socket, "notification.remove",
                JSONObject().put("sourceKey", event.sourceKey), event.id)
            NotificationEvent.Clear -> sendNotificationSnapshot(socket, emptyList())
            NotificationEvent.Resync -> Unit
        }
    }

    private fun sendNotificationUpsert(socket: SSLSocket, notification: PhoneNotification,
        id: String = UUID.randomUUID().toString()) {
        request(socket, "notification.upsert", JSONObject()
            .put("sourceKey", notification.sourceKey)
            .put("packageName", notification.packageName)
            .put("app", notification.app)
            .put("title", notification.title)
            .put("body", notification.body)
            .put("postedAtMs", notification.postedAtMs), id)
    }

    private fun request(socket: SSLSocket, operation: String, body: JSONObject,
        id: String = UUID.randomUUID().toString()): EnvelopeCodec.Envelope {
        send(socket, EnvelopeCodec.Envelope(kind = "request", id = id,
            operation = operation, body = body))
        val reply = read(socket)
        if (reply.kind == "error")
            throw IllegalStateException(reply.body.optString("message", "Desktop rejected request"))
        require(reply.kind == "response" && reply.requestId == id) {
            "Desktop did not acknowledge $operation"
        }
        return reply
    }

    private fun sendHello(socket: SSLSocket, deviceId: String) {
        send(socket, EnvelopeCodec.Envelope(
            kind = "hello", id = UUID.randomUUID().toString(),
            body = JSONObject().put("deviceId", deviceId)
                .put("capabilities", JSONArray().put("share.text")
                    .put("notifications.forward").put("transfer.send")
                    .put("share.receive")),
        ))
        val reply = read(socket)
        require(reply.kind == "hello" && reply.body.getString("deviceId") == deviceId) {
            "Desktop did not confirm the paired identity"
        }
    }

    private fun connect(host: String, port: Int, fingerprint: String): SSLSocket {
        require(fingerprint.matches(Regex("[0-9a-f]{64}")))
        val context = SSLContext.getInstance("TLSv1.3")
        context.init(AndroidIdentity.keyManagers(), arrayOf(PinnedTrustManager(fingerprint)), SecureRandom())
        val plain = Socket()
        try {
            plain.connect(InetSocketAddress(host, port), 5_000)
            plain.soTimeout = 10_000
            val socket = context.socketFactory.createSocket(plain, host, port, true) as SSLSocket
            socket.enabledProtocols = arrayOf("TLSv1.3")
            socket.startHandshake()
            return socket
        } catch (failure: Exception) {
            plain.close()
            throw failure
        }
    }

    private fun send(socket: SSLSocket, envelope: EnvelopeCodec.Envelope) {
        socket.outputStream.write(EnvelopeCodec.encode(envelope))
        socket.outputStream.flush()
    }

    private fun read(socket: SSLSocket): EnvelopeCodec.Envelope {
        val decoder = FrameDecoder()
        val buffer = ByteArray(8192)
        while (true) {
            val count = socket.inputStream.read(buffer)
            check(count >= 0) { "Desktop closed the connection" }
            val frames = decoder.feed(buffer.copyOf(count))
            if (frames.isNotEmpty()) return frames.first()
        }
    }

    private class PinnedTrustManager(private val expected: String) : X509TrustManager {
        override fun checkClientTrusted(chain: Array<out X509Certificate>, authType: String) =
            throw UnsupportedOperationException("Client verification is not used here")

        override fun checkServerTrusted(chain: Array<out X509Certificate>, authType: String) {
            require(chain.size == 1) { "Unexpected desktop certificate chain" }
            chain[0].checkValidity()
            val actual = MessageDigest.getInstance("SHA-256").digest(chain[0].encoded)
                .joinToString("") { "%02x".format(it) }
            val matched = MessageDigest.isEqual(actual.toByteArray(), expected.toByteArray())
            require(matched) {
                "Desktop certificate differs from the pairing invitation"
            }
        }

        override fun getAcceptedIssuers(): Array<X509Certificate> = emptyArray()
    }
}
