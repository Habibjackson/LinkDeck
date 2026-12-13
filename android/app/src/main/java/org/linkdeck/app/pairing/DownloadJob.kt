package org.linkdeck.app.pairing

import org.json.JSONObject

/** Approval binds the exact offer, desktop identity and destination, never an IP address. */
internal data class DownloadJob(
    val deviceId: String,
    val fingerprint: String,
    val file: PairingClient.DesktopFile,
    val folder: String,
    val phase: Phase = Phase.DOWNLOAD,
) {
    enum class Phase { DOWNLOAD, PAUSED, PUBLISHING, CONFIRM }

    fun belongsTo(desktop: TrustedDesktop): Boolean =
        deviceId == desktop.deviceId && fingerprint == desktop.certificateSha256

    fun canResume(desktop: TrustedDesktop, offer: PairingClient.DesktopFile,
        destination: String): Boolean = belongsTo(desktop) && file == offer &&
        (phase == Phase.CONFIRM || (phase == Phase.DOWNLOAD && folder == destination))

    fun encode(): String = JSONObject()
        .put("device", deviceId).put("pin", fingerprint).put("folder", folder)
        .put("id", file.id).put("name", file.fileName).put("size", file.size)
        .put("hash", file.sha256).put("phase", phase.name).toString()

    companion object {
        fun decode(data: String): DownloadJob {
            val json = JSONObject(data)
            return DownloadJob(json.getString("device"), json.getString("pin"),
                PairingClient.DesktopFile(json.getString("id"), json.getString("name"),
                    json.getLong("size"), json.getString("hash")),
                json.getString("folder"), Phase.valueOf(json.getString("phase")))
        }
    }
}
