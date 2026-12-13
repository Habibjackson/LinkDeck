package org.linkdeck.app.ui

import org.junit.Assert.assertEquals
import org.junit.Test

class SharingStateTest {
    @Test fun denialOffersRecoveryWithoutTurningSharingOn() {
        assertEquals(SharingState.OFF, SharingState.from(false, false, false))
        assertEquals(SharingState.DENIED, SharingState.from(false, false, true))
        assertEquals(SharingState.READY, SharingState.from(false, true, true))
        assertEquals(SharingState.READY, SharingState.from(false, true, false))
    }

    @Test fun settingsRecoverMissingAccessAndManageMediaSelection() {
        for (media in listOf(true, false)) {
            assertEquals(false, SharingState.OFF.showSettings(media))
            assertEquals(true, SharingState.DENIED.showSettings(media))
            assertEquals(true, SharingState.PAUSED.showSettings(media))
            assertEquals(media, SharingState.READY.showSettings(media))
            assertEquals(media, SharingState.SHARING.showSettings(media))
        }
    }

    @Test fun revokingAndRestoringAccessPreservesExistingOptIn() {
        for (denied in listOf(true, false)) {
            assertEquals(SharingState.PAUSED, SharingState.from(true, false, denied))
            assertEquals(SharingState.SHARING, SharingState.from(true, true, denied))
        }
    }
}
