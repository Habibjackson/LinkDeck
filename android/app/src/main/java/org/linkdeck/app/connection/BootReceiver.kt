package org.linkdeck.app.connection

import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.os.Build
import android.util.Log
import org.linkdeck.app.pairing.TrustedDesktopStore

class BootReceiver : BroadcastReceiver() {
    override fun onReceive(context: Context, intent: Intent) {
        val store = TrustedDesktopStore(context)
        if (intent.action != Intent.ACTION_BOOT_COMPLETED
            && intent.action != Intent.ACTION_MY_PACKAGE_REPLACED) return
        if (store.current() == null
            || !store.autoConnectEnabled()) return
        if (Build.VERSION.SDK_INT >= 37 && context.checkSelfPermission(
                "android.permission.ACCESS_LOCAL_NETWORK")
            != PackageManager.PERMISSION_GRANTED) return
        try {
            context.startForegroundService(Intent(context, DesktopConnectionService::class.java))
        } catch (failure: RuntimeException) {
            // OEM policy may prevent an automatic start. Opening the app retries it.
            Log.w("LinkDeckConnection",
                "Automatic start unavailable: ${failure.javaClass.simpleName}")
        }
    }
}
