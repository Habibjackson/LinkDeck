package org.linkdeck.app.pairing

import android.content.Context

data class TrustedDesktop(
    val deviceId: String,
    val host: String,
    val port: Int,
    val certificateSha256: String,
)

/** Metadata only. The private key is stored by AndroidIdentity in Android Keystore. */
class TrustedDesktopStore(context: Context) {
    private val preferences = context.getSharedPreferences("trusted-desktop-v1", Context.MODE_PRIVATE)

    fun current(): TrustedDesktop? {
        val id = preferences.getString("deviceId", null) ?: return null
        val host = preferences.getString("host", null) ?: return null
        val fingerprint = preferences.getString("certificateSha256", null) ?: return null
        val port = preferences.getInt("port", 0)
        if (port !in 1..65535 || !fingerprint.matches(Regex("[0-9a-f]{64}"))) return null
        return TrustedDesktop(id, host, port, fingerprint)
    }

    fun save(desktop: TrustedDesktop) {
        check(preferences.edit()
            .putString("deviceId", desktop.deviceId)
            .putString("host", desktop.host)
            .putInt("port", desktop.port)
            .putString("certificateSha256", desktop.certificateSha256)
            .putBoolean("autoConnect", true)
            .commit()) { "Unable to save trusted desktop" }
    }

    fun autoConnectEnabled(): Boolean = preferences.getBoolean("autoConnect", false)

    fun setAutoConnectEnabled(enabled: Boolean) {
        check(preferences.edit().putBoolean("autoConnect", enabled).commit()) {
            "Unable to update background connection setting"
        }
    }

    fun clear() { preferences.edit().clear().apply() }
}
