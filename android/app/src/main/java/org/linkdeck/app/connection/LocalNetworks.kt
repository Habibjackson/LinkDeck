package org.linkdeck.app.connection

import java.net.Inet4Address
import java.net.NetworkInterface

/** Tells whether a saved desktop address can still be reached on a directly attached network. */
internal object LocalNetworks {
    data class Subnet(val address: ByteArray, val prefixLength: Int)

    /** Names and IPv6 literals are reported as reachable so they are still dialed first. */
    fun contains(host: String, subnets: List<Subnet> = attachedSubnets()): Boolean {
        val target = parseIpv4(host) ?: return true
        return subnets.any { matches(target, it) }
    }

    fun parseIpv4(host: String): ByteArray? {
        val parts = host.split('.')
        if (parts.size != 4) return null
        return ByteArray(4) { index ->
            val part = parts[index]
            if (part.isEmpty() || part.length > 3 || !part.all(Char::isDigit)) return null
            val value = part.toInt()
            if (value > 255) return null
            value.toByte()
        }
    }

    private fun matches(target: ByteArray, subnet: Subnet): Boolean {
        if (subnet.address.size != 4 || subnet.prefixLength !in 1..32) return false
        var remaining = subnet.prefixLength
        for (index in 0 until 4) {
            if (remaining <= 0) break
            val bits = minOf(8, remaining)
            val mask = (0xff shl (8 - bits)) and 0xff
            if ((target[index].toInt() and mask) != (subnet.address[index].toInt() and mask))
                return false
            remaining -= bits
        }
        return true
    }

    private fun attachedSubnets(): List<Subnet> = try {
        NetworkInterface.getNetworkInterfaces().asSequence()
            .filter { it.isUp && !it.isLoopback && !it.isPointToPoint }
            .flatMap { it.interfaceAddresses.asSequence() }
            .filter { it.address is Inet4Address }
            .map { Subnet(it.address.address, it.networkPrefixLength.toInt()) }
            .toList()
    } catch (_: Exception) {
        emptyList()
    }
}
