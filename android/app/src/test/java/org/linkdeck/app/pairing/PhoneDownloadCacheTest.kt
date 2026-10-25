package org.linkdeck.app.pairing

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder

class PhoneDownloadCacheTest {
    @get:Rule val temporary = TemporaryFolder()

    @Test fun clearsOnlyIncompleteUuidFiles() {
        val directory = temporary.newFolder("incoming")
        val id = "84094243-b984-4de0-b1e5-9897ef62e686"
        val partial = directory.resolve("$id.part").apply { writeText("incomplete") }
        val ready = directory.resolve("$id.ready").apply { writeText("verified") }
        val unrelated = directory.resolve("notes.part").apply { writeText("keep") }

        assertEquals(PhoneDownloadCache.Cleared(1, 10),
            PhoneDownloadCache.clearIncomplete(directory))
        assertFalse(partial.exists())
        assertTrue(ready.exists())
        assertTrue(unrelated.exists())
    }
}
