package org.linkdeck.app.discovery

import android.content.Context
import android.net.nsd.NsdManager
import android.net.nsd.NsdServiceInfo
import android.net.wifi.WifiManager
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.util.Log
import java.net.Inet4Address
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit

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
                executor.execute {
                    if (listener !== this) return@execute
                    Log.w("LinkDeckDiscovery", "NSD start failed: $errorCode")
                    stop()
                }
            }
            override fun onStopDiscoveryFailed(serviceType: String, errorCode: Int) = Unit
            override fun onDiscoveryStarted(serviceType: String) {
                Log.i("LinkDeckDiscovery", "NSD browse started")
            }
            override fun onDiscoveryStopped(serviceType: String) = Unit

            override fun onServiceFound(serviceInfo: NsdServiceInfo) {
                executor.execute {
                    if (listener === this) resolve(serviceInfo, this)
                }
            }

            override fun onServiceLost(serviceInfo: NsdServiceInfo) {
                executor.execute {
                    if (listener !== this) return@execute
                    serviceCallbacks.remove(serviceInfo.serviceName)?.let {
                        unregister(it)
                    }
                    remove(serviceInfo.serviceName)
                }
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

    private fun resolve(serviceInfo: NsdServiceInfo, active: NsdManager.DiscoveryListener) {
        Log.i("LinkDeckDiscovery", "NSD candidate found")
        if (Build.VERSION.SDK_INT >= 34) {
            if (serviceCallbacks.containsKey(serviceInfo.serviceName)) return
            val callback = object : NsdManager.ServiceInfoCallback {
                override fun onServiceInfoCallbackRegistrationFailed(errorCode: Int) {
                    if (serviceCallbacks[serviceInfo.serviceName] !== this) return
                    Log.w("LinkDeckDiscovery", "NSD registration failed: $errorCode")
                    serviceCallbacks.remove(serviceInfo.serviceName)
                }
                override fun onServiceInfoCallbackUnregistered() = Unit
                override fun onServiceLost() {
                    if (serviceCallbacks[serviceInfo.serviceName] === this)
                        remove(serviceInfo.serviceName)
                }
                override fun onServiceUpdated(info: NsdServiceInfo) {
                    if (serviceCallbacks[serviceInfo.serviceName] !== this) return
                    // The desktop listens on IPv4 only. An IPv6-only result is
                    // skipped; the IPv4 record usually follows in a later update.
                    val host = info.hostAddresses.firstOrNull { it is Inet4Address }
                        ?.hostAddress
                    if (host == null) {
                        Log.i("LinkDeckDiscovery", "NSD candidate has no IPv4 address yet")
                        return
                    }
                    Log.i("LinkDeckDiscovery", "NSD candidate resolved")
                    update(Candidate(info.serviceName, host, info.port))
                }
            }
            serviceCallbacks[serviceInfo.serviceName] = callback
            try {
                manager.registerServiceInfoCallback(serviceInfo, executor, callback)
            } catch (failure: RuntimeException) {
                serviceCallbacks.remove(serviceInfo.serviceName)
                Log.w("LinkDeckDiscovery", "NSD registration failed", failure)
            }
        } else {
            @Suppress("DEPRECATION")
            manager.resolveService(serviceInfo, object : NsdManager.ResolveListener {
                override fun onResolveFailed(info: NsdServiceInfo, errorCode: Int) {
                    Log.w("LinkDeckDiscovery", "NSD resolve failed: $errorCode")
                }
                @Suppress("DEPRECATION")
                override fun onServiceResolved(info: NsdServiceInfo) {
                    val address = info.host as? Inet4Address ?: return
                    val host = address.hostAddress ?: return
                    executor.execute {
                        if (listener === active)
                            update(Candidate(info.serviceName, host, info.port))
                    }
                }
            })
        }
    }

    fun stop() {
        val active = listener ?: return
        listener = null
        serviceCallbacks.values.forEach(::unregister)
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

    private fun unregister(callback: NsdManager.ServiceInfoCallback) {
        if (Build.VERSION.SDK_INT < 34) return
        try {
            manager.unregisterServiceInfoCallback(callback)
        } catch (_: IllegalArgumentException) {
            // The platform may already have removed a failed registration.
        }
    }

    private fun update(candidate: Candidate) {
        if (candidate.port !in 1..65535) return
        candidates[candidate.name] = candidate
        onUpdate(candidates.values.toList())
    }

    private fun remove(name: String) {
        candidates.remove(name)
        onUpdate(candidates.values.toList())
    }

    companion object {
        /** Runs a short browse for a connection attempt on a worker thread. */
        fun findNearby(context: Context): List<Candidate> {
            val firstResult = CountDownLatch(1)
            val mainHandler = Handler(Looper.getMainLooper())
            var found = emptyList<Candidate>()
            val lock = Any()
            val browser = DesktopDiscovery(context) { candidates ->
                synchronized(lock) { found = candidates }
                if (candidates.isNotEmpty()) firstResult.countDown()
            }
            try {
                mainHandler.post {
                    try {
                        browser.start()
                    } catch (failure: RuntimeException) {
                        Log.w("LinkDeckDiscovery", "Discovery unavailable", failure)
                        firstResult.countDown()
                    }
                }
                if (firstResult.await(6, TimeUnit.SECONDS)) Thread.sleep(750)
                return synchronized(lock) { found }
            } finally {
                mainHandler.post { browser.stop() }
            }
        }
    }
}
