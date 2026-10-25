package org.linkdeck.app.discovery

import android.content.Context
import android.net.nsd.NsdManager
import android.net.nsd.NsdServiceInfo
import android.net.wifi.WifiManager
import android.os.Build
import android.util.Log
import java.net.Inet4Address

/** DNS-SD results are untrusted locators. Pairing still pins the desktop certificate. */
class DesktopDiscovery(context: Context, private val onUpdate: (List<Candidate>) -> Unit) {
    data class Candidate(val name: String, val host: String, val port: Int)

    private val manager = context.getSystemService(NsdManager::class.java)
    private val wifi = context.applicationContext.getSystemService(WifiManager::class.java)
    private val executor = context.mainExecutor
    private val candidates = mutableMapOf<String, Candidate>()
    private val serviceCallbacks = mutableMapOf<String, NsdManager.ServiceInfoCallback>()
    private var listener: NsdManager.DiscoveryListener? = null
    private var multicastLock: WifiManager.MulticastLock? = null

    fun start() {
        if (listener != null) return
        if (Build.VERSION.SDK_INT < 34) {
            multicastLock = wifi.createMulticastLock("linkdeck-nsd").apply {
                setReferenceCounted(false)
                acquire()
            }
        }
        val active = object : NsdManager.DiscoveryListener {
            override fun onStartDiscoveryFailed(serviceType: String, errorCode: Int) {
                Log.w("LinkDeckDiscovery", "NSD start failed: $errorCode")
                stop()
            }
            override fun onStopDiscoveryFailed(serviceType: String, errorCode: Int) = stop()
            override fun onDiscoveryStarted(serviceType: String) {
                Log.i("LinkDeckDiscovery", "NSD browse started")
            }
            override fun onDiscoveryStopped(serviceType: String) = Unit

            override fun onServiceFound(serviceInfo: NsdServiceInfo) {
                Log.i("LinkDeckDiscovery", "NSD candidate found")
                if (Build.VERSION.SDK_INT >= 34) {
                    if (serviceCallbacks.containsKey(serviceInfo.serviceName)) return
                    val callback = object : NsdManager.ServiceInfoCallback {
                        override fun onServiceInfoCallbackRegistrationFailed(errorCode: Int) {
                            Log.w("LinkDeckDiscovery", "NSD registration failed: $errorCode")
                            serviceCallbacks.remove(serviceInfo.serviceName)
                        }
                        override fun onServiceInfoCallbackUnregistered() = Unit
                        override fun onServiceLost() = remove(serviceInfo.serviceName)
                        override fun onServiceUpdated(info: NsdServiceInfo) {
                            val host = info.hostAddresses.firstOrNull { it is Inet4Address }
                                ?.hostAddress ?: return
                            Log.i("LinkDeckDiscovery", "NSD candidate resolved")
                            update(Candidate(info.serviceName, host, info.port))
                        }
                    }
                    serviceCallbacks[serviceInfo.serviceName] = callback
                    manager.registerServiceInfoCallback(serviceInfo, executor, callback)
                } else {
                    @Suppress("DEPRECATION")
                    manager.resolveService(serviceInfo, object : NsdManager.ResolveListener {
                        override fun onResolveFailed(info: NsdServiceInfo, errorCode: Int) {
                            Log.w("LinkDeckDiscovery", "NSD resolve failed: $errorCode")
                        }
                        @Suppress("DEPRECATION")
                        override fun onServiceResolved(info: NsdServiceInfo) {
                            val host = info.host?.hostAddress ?: return
                            update(Candidate(info.serviceName, host, info.port))
                        }
                    })
                }
            }

            override fun onServiceLost(serviceInfo: NsdServiceInfo) {
                serviceCallbacks.remove(serviceInfo.serviceName)?.let {
                    manager.unregisterServiceInfoCallback(it)
                }
                remove(serviceInfo.serviceName)
            }
        }
        listener = active
        try {
            manager.discoverServices("_linkdeck._tcp.", NsdManager.PROTOCOL_DNS_SD, active)
        } catch (failure: RuntimeException) {
            stop()
            throw failure
        }
    }

    fun stop() {
        val active = listener ?: return
        listener = null
        serviceCallbacks.values.forEach { manager.unregisterServiceInfoCallback(it) }
        serviceCallbacks.clear()
        candidates.clear()
        onUpdate(emptyList())
        multicastLock?.release()
        multicastLock = null
        try {
            manager.stopServiceDiscovery(active)
        } catch (_: IllegalArgumentException) {
            // The platform may already have stopped a failed discovery.
        }
    }

    private fun update(candidate: Candidate) {
        if (candidate.port !in 1..65535) return
        synchronized(candidates) {
            candidates[candidate.name] = candidate
            onUpdate(candidates.values.toList())
        }
    }

    private fun remove(name: String) {
        synchronized(candidates) {
            candidates.remove(name)
            onUpdate(candidates.values.toList())
        }
    }
}
