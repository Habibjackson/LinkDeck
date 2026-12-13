package org.linkdeck.app.connection

import org.junit.Assert.assertEquals
import org.junit.Test

class IncomingFileAlertsTest {
    private val first = setOf("pc/a")
    private val both = setOf("pc/a", "pc/b")

    @Test fun alertsOnlyForNewFiles() {
        assertEquals(FileAlertChange.SHOW, fileAlertChange(emptySet(), first, false))
        assertEquals(FileAlertChange.SHOW, fileAlertChange(first, both, true))
        assertEquals(FileAlertChange.KEEP, fileAlertChange(both, both, true))
        assertEquals(FileAlertChange.SHOW, fileAlertChange(first, setOf("pc/b"), true))
    }

    @Test fun dismissingSurvivesRepeatedPollsAndQueueShrinkage() {
        assertEquals(FileAlertChange.KEEP, fileAlertChange(both, both, false))
        assertEquals(FileAlertChange.KEEP, fileAlertChange(both, first, false))
        assertEquals(FileAlertChange.SHOW, fileAlertChange(first, both, false))
    }

    @Test fun visibleSummaryReconcilesAfterSaveOrCancellation() {
        assertEquals(FileAlertChange.UPDATE, fileAlertChange(both, first, true))
        assertEquals(FileAlertChange.CANCEL, fileAlertChange(first, emptySet(), true))
        assertEquals(FileAlertChange.KEEP, fileAlertChange(first, emptySet(), false))
    }

    @Test fun sameFileIdOnAnotherPairingIsNew() {
        assertEquals(FileAlertChange.SHOW, fileAlertChange(first, setOf("other/a"), false))
    }
}
