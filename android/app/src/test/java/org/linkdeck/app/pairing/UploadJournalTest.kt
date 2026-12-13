package org.linkdeck.app.pairing

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotEquals
import org.junit.Test

class UploadJournalTest {
    private val desktop = TrustedDesktop("pc", "pc.local", 24801, "a".repeat(64))

    @Test fun retryKeyRequiresSamePairingAndExactSource() {
        fun key(pc: TrustedDesktop = desktop, name: String = "photo.jpg", size: Long = 123,
            hash: String = "b".repeat(64), purpose: String = "photo") =
            UploadJournal.key(pc, name, size, hash, purpose)
        val original = key()
        assertEquals(original, key(desktop.copy(host = "new.local", port = 12345)))
        assertNotEquals(original, key(desktop.copy(deviceId = "other")))
        assertNotEquals(original, key(desktop.copy(certificateSha256 = "c".repeat(64))))
        assertNotEquals(original, key(name = "other.jpg"))
        assertNotEquals(original, key(size = 124))
        assertNotEquals(original, key(hash = "d".repeat(64)))
        assertNotEquals(original, key(purpose = "file"))
    }
}
