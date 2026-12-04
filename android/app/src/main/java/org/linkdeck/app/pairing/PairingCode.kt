package org.linkdeck.app.pairing

import org.json.JSONObject
import java.time.Instant
import java.util.Base64

/** A QR code is only an enrollment invitation; desktop approval is still mandatory. */
data class PairingCode(
    val host: String,
    val port: Int,
    val certificateSha256: String,
    val token: ByteArray,
    val expiresAt: Instant,
) {
    fun withHost(override: String): PairingCode {
        require(hostPattern.matches(override))
        return copy(host = override)
    }

    companion object {
        private const val LINK_PREFIX = "linkdeck://pair?data="
        private val fingerprintPattern = Regex("[0-9a-f]{64}")
        private val hostPattern = Regex("[A-Za-z0-9.:-]{1,253}")

        fun validHost(host: String): Boolean = hostPattern.matches(host)

        fun parse(text: String, now: Instant = Instant.now()): PairingCode {
            require(text.length <= 4096)
            val input = text.trim()
            val invitation = if (input.startsWith(LINK_PREFIX))
                Base64.getUrlDecoder().decode(input.removePrefix(LINK_PREFIX)).decodeToString()
            else input
            require(invitation.length <= 2048)
            val json = JSONObject(invitation)
            require(json.getInt("v") == 1)
            val host = json.getString("host")
            val port = json.getInt("port")
            val fingerprint = json.getString("certificateSha256")
            val token = Base64.getUrlDecoder().decode(json.getString("token"))
            val expiresAt = Instant.parse(json.getString("expiresAt"))
            require(validHost(host) && port in 1..65535)
            require(fingerprintPattern.matches(fingerprint) && token.size == 16)
            require(expiresAt.isAfter(now) && expiresAt.isBefore(now.plusSeconds(181)))
            return PairingCode(host, port, fingerprint, token, expiresAt)
        }
    }

    override fun equals(other: Any?): Boolean = other is PairingCode
        && host == other.host && port == other.port
        && certificateSha256 == other.certificateSha256
        && token.contentEquals(other.token) && expiresAt == other.expiresAt

    override fun hashCode(): Int = host.hashCode() * 31 + token.contentHashCode()
}
