package org.linkdeck.app.pairing

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class SafePhoneFileNameTest {
    @Test fun keepsExtensionAndAddsTransferIdentity() {
        assertEquals("photo (12345678).jpg",
            SafePhoneFileName.forTransfer("photo.jpg", "12345678-0000-0000-0000-000000000000"))
    }

    @Test fun boundsLongNamesAndExtensions() {
        for (name in listOf("x".repeat(236) + ".png", "a." + "z".repeat(238),
            "é".repeat(120))) {
            val safe = SafePhoneFileName.forTransfer(name,
                "12345678-0000-0000-0000-000000000000")
            assertTrue(safe.toByteArray(Charsets.UTF_8).size <= 240)
            assertTrue(safe.contains("12345678"))
        }
    }
}
