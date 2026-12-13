package org.linkdeck.app.protocol

import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertThrows
import org.junit.Test
import java.util.UUID
import java.io.ByteArrayInputStream

class EnvelopeCodecTest {
    @Test fun fragmentedAndCombinedFrames() {
        val input = EnvelopeCodec.Envelope(kind = "request", id = UUID.randomUUID().toString(),
            operation = "device.hello", body = JSONObject().put("name", "phone"))
        val frame = EnvelopeCodec.encode(input)
        val decoder = FrameDecoder()
        assertEquals(0, decoder.feed(frame.copyOfRange(0, 3)).size)
        val decoded = decoder.feed(frame.copyOfRange(3, frame.size) + frame)
        assertEquals(2, decoded.size)
        assertEquals("phone", decoded[0].body.getString("name"))
        assertEquals(input.id, decoded[1].id)
    }

    @Test fun rejectsFractionalVersion() {
        val invalid = """{"major":1.5,"minor":0,"kind":"hello","id":"11111111-1111-1111-1111-111111111111","body":{}}"""
        assertThrows(IllegalArgumentException::class.java) {
            EnvelopeCodec.decode(invalid.toByteArray())
        }
    }

    @Test fun rejectsOversizedLengthBeforeAllocatingPayload() {
        val decoder = FrameDecoder()
        assertThrows(IllegalArgumentException::class.java) {
            decoder.feed(byteArrayOf(0, 1, 0, 1))
        }
    }

    @Test fun decodesSharedFixtures() {
        for (name in listOf("hello-v1.json", "event-v1.json", "clipboard-v1.json")) {
            val resource = requireNotNull(javaClass.classLoader?.getResourceAsStream(name))
            val decoded = EnvelopeCodec.decode(resource.use { it.readBytes() })
            assertEquals(1, decoded.major)
        }
    }

    @Test fun exactReadLeavesTransferBytesAvailable() {
        val frame = EnvelopeCodec.encode(EnvelopeCodec.Envelope(kind = "response",
            id = UUID.randomUUID().toString(), requestId = UUID.randomUUID().toString()))
        val rawBytes = byteArrayOf(0, 1, 2, 3, 4)
        val stream = ByteArrayInputStream(frame + rawBytes)
        assertEquals("response", EnvelopeCodec.readFrame(stream).kind)
        assertEquals(rawBytes.toList(), stream.readBytes().toList())
    }
}
