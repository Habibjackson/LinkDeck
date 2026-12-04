package org.linkdeck.app.pairing

import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertThrows
import org.junit.Test
import java.time.Instant
import java.util.Base64

class PairingCodeTest {
    @Test fun decodesGroupedManualPairingCode() {
        val code = ManualPairingCode.parse(" ooog-4or4 0m30-e209-185g-r38e ")
        assertEquals("00010203040506070809", code.fingerprintPrefix)
        assertArrayEquals(byteArrayOf(10, 11, 12, 13, 14), code.token)
        assertThrows(IllegalArgumentException::class.java) { ManualPairingCode.parse("123456") }
    }

    @Test fun acceptsOnlyShortLivedInvitations() {
        val now = Instant.parse("2026-10-25T00:00:00Z")
        val json = JSONObject().put("v", 1).put("host", "192.168.1.12")
            .put("port", 45123).put("certificateSha256", "a".repeat(64))
            .put("token", Base64.getUrlEncoder().withoutPadding().encodeToString(ByteArray(16)))
            .put("expiresAt", now.plusSeconds(120).toString())
        assertEquals(45123, PairingCode.parse(json.toString(), now).port)
        val link = "linkdeck://pair?data=" + Base64.getUrlEncoder().withoutPadding()
            .encodeToString(json.toString().encodeToByteArray())
        assertEquals(PairingCode.parse(json.toString(), now), PairingCode.parse(" $link\n", now))
        assertThrows(IllegalArgumentException::class.java) {
            PairingCode.parse(link, now.plusSeconds(121))
        }
    }
}
