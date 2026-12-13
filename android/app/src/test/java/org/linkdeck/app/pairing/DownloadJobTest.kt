package org.linkdeck.app.pairing

import org.junit.Assert.*
import org.junit.Test

class DownloadJobTest {
    private val desktop = TrustedDesktop("desktop", "old.local", 24801, "1".repeat(64))
    private val file = PairingClient.DesktopFile("id", "Résumé.pdf", 5_000_000_000L, "2".repeat(64))
    private val job = DownloadJob(desktop.deviceId, desktop.certificateSha256, file, "content://folder")

    @Test fun survivesRestartAndEndpointRediscovery() {
        val restored = DownloadJob.decode(job.encode())
        assertEquals(job, restored)
        assertTrue(restored.canResume(desktop.copy(host = "new.local"), file, job.folder))
    }

    @Test fun neverReusesApprovalForAnotherFileOrPairing() {
        for (changed in listOf(file.copy(id = "other"), file.copy(fileName = "other"),
            file.copy(size = 15), file.copy(sha256 = "a".repeat(64))))
            assertFalse(job.canResume(desktop, changed, job.folder))
        assertFalse(job.canResume(desktop.copy(deviceId = "other"), file, job.folder))
        assertFalse(job.canResume(desktop.copy(certificateSha256 = "new"), file, job.folder))
        assertFalse(job.canResume(desktop, file, ""))
    }

    @Test fun pauseAndAmbiguousPublicationRequireUserActionAfterRestart() {
        for (phase in listOf(DownloadJob.Phase.PAUSED, DownloadJob.Phase.PUBLISHING)) {
            val restored = DownloadJob.decode(job.copy(phase = phase).encode())
            assertFalse(restored.canResume(desktop, file, job.folder))
        }
    }

    @Test fun confirmationSurvivesFolderChangeButRemainsScopedToTheOffer() {
        val saved = DownloadJob.decode(job.copy(phase = DownloadJob.Phase.CONFIRM).encode())
        assertEquals(DownloadJob.Phase.CONFIRM, saved.phase)
        assertTrue(saved.canResume(desktop, file, ""))
        assertFalse(saved.canResume(desktop, file.copy(size = 123), ""))
        assertFalse(saved.canResume(desktop.copy(deviceId = "other"), file, ""))
    }
}
