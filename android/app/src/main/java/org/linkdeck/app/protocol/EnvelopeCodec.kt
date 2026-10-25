package org.linkdeck.app.protocol

import org.json.JSONObject
import java.io.DataInputStream
import java.io.InputStream
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.UUID

/** v1 control frames. TLS authentication is required by the connection layer. */
object EnvelopeCodec {
    const val MAX_CONTROL_BYTES = 64 * 1024

    data class Envelope(
        val major: Int = 1,
        val minor: Int = 0,
        val kind: String,
        val id: String,
        val body: JSONObject = JSONObject(),
        val operation: String? = null,
        val requestId: String? = null,
        val eventId: String? = null,
        val cursor: Long? = null,
    )

    fun encode(envelope: Envelope): ByteArray {
        require(envelope.major in 1..255 && envelope.minor in 0..255)
        require(envelope.kind in setOf("hello", "request", "response", "event", "error"))
        require(validId(envelope.id))
        if (envelope.kind == "request" || envelope.kind == "event")
            require(!envelope.operation.isNullOrEmpty())
        if (envelope.kind == "response" || envelope.kind == "error")
            require(validId(envelope.requestId))
        if (envelope.kind == "event") {
            require(validId(envelope.eventId))
            require(envelope.cursor != null && envelope.cursor in 0..9_007_199_254_740_991L)
        }
        val json = JSONObject()
            .put("major", envelope.major)
            .put("minor", envelope.minor)
            .put("kind", envelope.kind)
            .put("id", envelope.id)
            .put("body", envelope.body)
        envelope.operation?.let { json.put("operation", it) }
        envelope.requestId?.let { json.put("requestId", it) }
        envelope.eventId?.let { json.put("eventId", it) }
        envelope.cursor?.let { json.put("cursor", it) }
        val payload = json.toString().toByteArray(Charsets.UTF_8)
        require(payload.size in 1..MAX_CONTROL_BYTES)
        return ByteBuffer.allocate(payload.size + 4).order(ByteOrder.BIG_ENDIAN)
            .putInt(payload.size).put(payload).array()
    }

    fun decode(payload: ByteArray): Envelope {
        require(payload.size in 1..MAX_CONTROL_BYTES)
        val json = JSONObject(String(payload, Charsets.UTF_8))
        val major = exactInteger(json, "major", 1, 255)
        val minor = exactInteger(json, "minor", 0, 255)
        val kind = json.getString("kind")
        val id = json.getString("id")
        require(kind in setOf("hello", "request", "response", "event", "error") && validId(id))
        val body = json.getJSONObject("body")
        val operation = json.optString("operation").ifEmpty { null }
        val requestId = json.optString("requestId").ifEmpty { null }
        val eventId = json.optString("eventId").ifEmpty { null }
        val cursor = if (json.has("cursor")) exactLong(json, "cursor") else null
        if (kind == "request" || kind == "event") require(!operation.isNullOrEmpty())
        if (kind == "response" || kind == "error") require(validId(requestId))
        if (kind == "event") {
            require(validId(eventId) && cursor != null)
        }
        return Envelope(major, minor, kind, id, body, operation, requestId, eventId, cursor)
    }

    /** Reads one frame exactly, leaving subsequent raw transfer bytes untouched. */
    fun readFrame(input: InputStream): Envelope {
        val stream = DataInputStream(input)
        val length = stream.readInt()
        require(length in 1..MAX_CONTROL_BYTES)
        val payload = ByteArray(length)
        stream.readFully(payload)
        return decode(payload)
    }

    private fun exactInteger(json: JSONObject, field: String, low: Int, high: Int): Int {
        val value = json.get(field)
        require(value is Number)
        val number = value.toDouble()
        require(number.isFinite() && number % 1.0 == 0.0 && number >= low && number <= high)
        return number.toInt()
    }

    private fun exactLong(json: JSONObject, field: String): Long {
        val value = json.get(field)
        require(value is Number)
        val number = value.toDouble()
        require(number.isFinite() && number % 1.0 == 0.0
            && number >= 0 && number <= 9_007_199_254_740_991.0)
        return number.toLong()
    }

    private fun validId(value: String?): Boolean {
        if (value == null) return false
        return try {
            UUID.fromString(value)
            true
        } catch (_: IllegalArgumentException) {
            false
        }
    }
}

/** Holds at most one 64 KiB frame while accepting arbitrarily fragmented reads. */
class FrameDecoder {
    private val header = ByteArray(4)
    private var headerUsed = 0
    private var payload = ByteArray(0)
    private var payloadUsed = 0

    fun feed(bytes: ByteArray): List<EnvelopeCodec.Envelope> {
        val frames = mutableListOf<EnvelopeCodec.Envelope>()
        var offset = 0
        while (offset < bytes.size) {
            if (headerUsed < 4) {
                val count = minOf(4 - headerUsed, bytes.size - offset)
                bytes.copyInto(header, headerUsed, offset, offset + count)
                headerUsed += count
                offset += count
                if (headerUsed < 4) break
                val length = ByteBuffer.wrap(header).order(ByteOrder.BIG_ENDIAN).int
                require(length in 1..EnvelopeCodec.MAX_CONTROL_BYTES)
                payload = ByteArray(length)
                payloadUsed = 0
            }
            val count = minOf(payload.size - payloadUsed, bytes.size - offset)
            bytes.copyInto(payload, payloadUsed, offset, offset + count)
            payloadUsed += count
            offset += count
            if (payloadUsed == payload.size) {
                frames += EnvelopeCodec.decode(payload)
                headerUsed = 0
                payload = ByteArray(0)
                payloadUsed = 0
            }
        }
        return frames
    }

    fun reset() {
        headerUsed = 0
        payload = ByteArray(0)
        payloadUsed = 0
    }
}
