package org.linkdeck.app.pairing

import android.content.Context
import android.content.Intent
import android.net.Uri
import android.provider.DocumentsContract

/** A user-selected SAF folder for desktop files; the default remains Downloads/LinkDeck. */
class PhoneSaveDestination(private val context: Context) {
    private val preferences = context.getSharedPreferences("phone_save_destination_v1",
        Context.MODE_PRIVATE)
    private val grantFlags = Intent.FLAG_GRANT_READ_URI_PERMISSION or
        Intent.FLAG_GRANT_WRITE_URI_PERMISSION

    fun hasCustomFolder(): Boolean = synchronized(lock) {
        preferences.getString("tree", null) != null
    }

    fun selectedTree(): Uri? = synchronized(lock) {
        val saved = preferences.getString("tree", null) ?: return@synchronized null
        val uri = Uri.parse(saved)
        check(context.contentResolver.persistedUriPermissions.any {
            it.uri == uri && it.isReadPermission && it.isWritePermission
        }) { "Selected phone save folder access expired; choose it again or use the default" }
        uri
    }

    fun useFolder(uri: Uri, resultFlags: Int) = synchronized(lock) {
        require(uri.scheme == "content" && DocumentsContract.isTreeUri(uri)) {
            "Choose a folder in the system picker"
        }
        require(resultFlags and grantFlags == grantFlags) {
            "The selected folder needs read and write access"
        }
        val resolver = context.contentResolver
        resolver.takePersistableUriPermission(uri, grantFlags)
        val previous = preferences.getString("tree", null)
        if (!preferences.edit().putString("tree", uri.toString()).commit()) {
            if (previous != uri.toString()) releaseIfHeld(uri)
            error("Cannot save the selected folder")
        }
        if (previous != null && previous != uri.toString()) {
            releaseIfHeld(Uri.parse(previous))
        }
    }

    fun useDefault() = synchronized(lock) {
        val saved = preferences.getString("tree", null) ?: return@synchronized
        val old = Uri.parse(saved)
        releaseIfHeld(old)
        check(preferences.edit().remove("tree").commit()) {
            "Cannot reset the phone save folder"
        }
    }

    private fun releaseIfHeld(uri: Uri) {
        val resolver = context.contentResolver
        val held = resolver.persistedUriPermissions.firstOrNull { it.uri == uri } ?: return
        val flags = (if (held.isReadPermission) Intent.FLAG_GRANT_READ_URI_PERMISSION else 0) or
            (if (held.isWritePermission) Intent.FLAG_GRANT_WRITE_URI_PERMISSION else 0)
        if (flags != 0) resolver.releasePersistableUriPermission(uri, flags)
    }

    companion object { private val lock = Any() }
}
