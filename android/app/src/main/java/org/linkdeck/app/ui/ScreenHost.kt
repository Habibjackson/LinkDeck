package org.linkdeck.app.ui

import android.app.Activity
import org.linkdeck.app.pairing.TrustedDesktopStore

/** What a screen card may ask of the activity that hosts it. */
internal interface ScreenHost {
    val activity: Activity
    val trustedStore: TrustedDesktopStore

    /** Shows feedback for a phone action. */
    fun showStatus(message: String)

    /** Runs blocking network or storage work off the main thread. */
    fun runInBackground(task: () -> Unit)

    /** Returns false after asking for the local-network permission it lacks. */
    fun localNetworkReady(): Boolean

    fun startBackgroundConnection(reconnect: Boolean = false)

    /** Asks the connection service to push photos, contacts and calls now. */
    fun requestPhoneDataSync()

    /** Re-reads the photo, contact and call permissions into their cards. */
    fun refreshPhoneDataControls()
}

/** Request codes shared by the cards and the activity's result callbacks. */
internal object RequestCodes {
    const val LOCAL_NETWORK = 1001
    const val SAVE_FOLDER = 2004
    const val MEDIA_PERMISSION = 2005
    const val CONTACTS_PERMISSION = 2006
    const val CALLS_PERMISSION = 2007
    const val WALLPAPER_PERMISSION = 2008
    const val PAIRING_SCAN = 2009
    const val CAMERA_PERMISSION = 2010
    const val FILE_ALERTS = 2011
    const val PICK_FILES = 2012
}
