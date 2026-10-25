package org.linkdeck.app.connection

import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.util.Log
import org.linkdeck.app.pairing.TrustedDesktopStore

class BootReceiver : BroadcastReceiver() {
    override fun onReceive(context: Context, intent: Intent) {
        val store = TrustedDesktopStore(context)
        if (intent.action != Intent.ACTION_BOOT_COMPLETED || store.current() == null
            || !store.autoConnectEnabled()) return
        try {
            context.startForegroundService(Intent(context, DesktopConnectionService::class.java))
        } catch (failure: RuntimeException) {
            // OEM policy may prevent a boot start. Opening the app retries it.
            Log.w("LinkDeckConnection", "Boot start unavailable: ${failure.javaClass.simpleName}")
        }
    }
}
