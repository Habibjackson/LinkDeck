package org.linkdeck.app.connection

import org.linkdeck.app.pairing.TrustedDesktop

internal enum class ConnectionState {
    ON_DEMAND, STOPPED, CONNECTING, CONNECTED, RECONNECTING, IDENTITY_CHANGED
}

/** Process-local, main-thread view of the background session. Never persisted. */
internal class DesktopSession {
    private var peer: TrustedDesktop? = null
    private var state = ConnectionState.STOPPED
    private val observers = mutableSetOf<() -> Unit>()

    fun observe(observer: () -> Unit) { observers.add(observer) }
    fun remove(observer: () -> Unit) { observers.remove(observer) }

    fun publish(desktop: TrustedDesktop?, next: ConnectionState) {
        if (peer == desktop && state == next) return
        peer = desktop
        state = next
        observers.toList().forEach { it() }
    }

    fun stateFor(desktop: TrustedDesktop, keepConnected: Boolean): ConnectionState {
        if (!keepConnected) return ConnectionState.ON_DEMAND
        val active = peer ?: return ConnectionState.STOPPED
        if (active.deviceId != desktop.deviceId || active.certificateSha256 != desktop.certificateSha256)
            return ConnectionState.STOPPED
        return state
    }
}
