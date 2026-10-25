package org.linkdeck.app.pairing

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
import javax.net.ssl.SSLContext
import javax.net.ssl.SSLSocket
import javax.net.ssl.X509TrustManager

/** Blocking local-network TLS exchange; invoke only from a worker thread. */
class PairingClient {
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
                    .put("notifications.forward")),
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
