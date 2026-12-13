package org.linkdeck.app.connection

import org.junit.Assert.assertEquals
import org.junit.Test
import org.linkdeck.app.pairing.TrustedDesktop

class DesktopSessionTest {
    private val session = DesktopSession()
    private val pc = TrustedDesktop("pc", "192.0.2.1", 24801, "a".repeat(64))

    @Test fun pairingAndPreferencesDoNotImplyALiveSession() {
        assertEquals(ConnectionState.STOPPED, session.stateFor(pc, true))
        session.publish(pc, ConnectionState.CONNECTING)
        assertEquals(ConnectionState.CONNECTING, session.stateFor(pc, true))
        session.publish(pc, ConnectionState.CONNECTED)
        assertEquals(ConnectionState.CONNECTED, session.stateFor(pc, true))
        assertEquals(ConnectionState.ON_DEMAND, session.stateFor(pc, false))
        session.publish(null, ConnectionState.STOPPED)
        assertEquals(ConnectionState.STOPPED, session.stateFor(pc, true))
    }

    @Test fun addressChangesPreserveIdentityButNewPairingsDoNotInheritStatus() {
        session.publish(pc, ConnectionState.CONNECTED)
        assertEquals(ConnectionState.CONNECTED, session.stateFor(pc.copy(host = "192.0.2.2"), true))
        assertEquals(ConnectionState.STOPPED, session.stateFor(pc.copy(deviceId = "other"), true))
        assertEquals(ConnectionState.STOPPED, session.stateFor(pc.copy(certificateSha256 = "b".repeat(64)), true))
    }

    @Test fun visibleScreenGetsChangesOnceAndCanUnsubscribe() {
        val updates = mutableListOf<ConnectionState>()
        val observe: () -> Unit = { updates.add(session.stateFor(pc, true)) }
        session.observe(observe)
        session.publish(pc, ConnectionState.RECONNECTING)
        session.publish(pc, ConnectionState.RECONNECTING)
        session.publish(pc, ConnectionState.IDENTITY_CHANGED)
        session.remove(observe)
        session.publish(pc, ConnectionState.CONNECTED)
        assertEquals(listOf(ConnectionState.RECONNECTING, ConnectionState.IDENTITY_CHANGED), updates)
    }
}
