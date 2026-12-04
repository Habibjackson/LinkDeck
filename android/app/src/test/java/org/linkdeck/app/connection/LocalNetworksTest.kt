package org.linkdeck.app.connection

import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class LocalNetworksTest {
    private fun subnet(address: String, prefix: Int) =
        LocalNetworks.Subnet(LocalNetworks.parseIpv4(address)!!, prefix)

    private val hotspot = listOf(subnet("10.47.246.204", 24))

    @Test fun addressOnAttachedSubnetIsLocal() {
        assertTrue(LocalNetworks.contains("10.47.246.20", hotspot))
    }

    @Test fun addressFromAnEarlierNetworkIsNotLocal() {
        assertFalse(LocalNetworks.contains("10.243.44.20", hotspot))
        assertFalse(LocalNetworks.contains("10.47.246.20", emptyList()))
    }

    @Test fun prefixesThatSplitAByteAreCompared() {
        val wide = listOf(subnet("192.168.4.1", 22))
        assertTrue(LocalNetworks.contains("192.168.7.250", wide))
        assertFalse(LocalNetworks.contains("192.168.8.1", wide))
    }

    @Test fun namesAndMalformedAddressesAreStillDialed() {
        assertTrue(LocalNetworks.contains("desktop.local", hotspot))
        assertTrue(LocalNetworks.contains("fe80::1", hotspot))
        assertNull(LocalNetworks.parseIpv4("10.0.0.256"))
        assertNull(LocalNetworks.parseIpv4("10.0.0"))
    }
}
