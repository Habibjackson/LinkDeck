package org.linkdeck.app.pairing

import android.content.Context
import android.content.Intent
import android.graphics.Bitmap
import android.net.Uri
import android.provider.MediaStore
import android.provider.OpenableColumns
import android.util.Size
import org.json.JSONObject
import java.io.ByteArrayOutputStream
import java.time.Instant
import java.time.LocalDate
import java.time.ZoneId
import java.util.UUID

/** Metadata for media explicitly selected through ACTION_OPEN_DOCUMENT. */
class SelectedMediaCatalog(private val context: Context) {
    data class Item(val id: String, val uri: Uri, val fileName: String,
        val mime: String, val size: Long, val captureDate: String)

    fun remember(uri: Uri): Item {
        val resolver = context.contentResolver
        val mime = resolver.getType(uri) ?: error("Selected item has no media type")
        require(mime.startsWith("image/") || mime.startsWith("video/")) {
            "Selected item is not a photo or video"
        }
        var name = "selected-media"
        var size = 0L
        resolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE),
            null, null, null)?.use { cursor ->
            if (cursor.moveToFirst()) {
                name = cursor.getString(0) ?: name
                if (!cursor.isNull(1)) size = cursor.getLong(1)
            }
        }
        name = name.replace(Regex("[\\\\/\\p{Cntrl}]"), "_")
            .trim().ifEmpty { "selected-media" }
        while (name.toByteArray(Charsets.UTF_8).size > 240)
            name = name.dropLast(1)
        require(name != "." && name != ".." && size in 0..100_000_000_000L)
        val taken = runCatching {
            resolver.query(uri, arrayOf(MediaStore.MediaColumns.DATE_TAKEN),
                null, null, null)?.use { cursor ->
                if (cursor.moveToFirst() && !cursor.isNull(0)) cursor.getLong(0)
                else null
            }
        }.getOrNull()
        val captureDate = taken?.takeIf { it > 0 }?.let {
            Instant.ofEpochMilli(it).atZone(ZoneId.systemDefault()).toLocalDate()
        }?.takeIf { it.year >= 2000 && !it.isAfter(LocalDate.now().plusDays(1)) }
            ?.toString() ?: ""
        val id = synchronized(prefsLock) {
            val prefs = context.getSharedPreferences("selected_media_catalog_v1",
                Context.MODE_PRIVATE)
            val records = JSONObject(prefs.getString("items", "{}") ?: "{}")
            val uriText = uri.toString()
            val chosen = records.optString(uriText).takeIf { it.isNotEmpty() }
                ?: UUID.randomUUID().toString()
            require(records.has(uriText) || records.length() < 500) {
                "The selected media catalog is full"
            }
            records.put(uriText, chosen)
            check(prefs.edit().putString("items", records.toString()).commit()) {
                "Cannot save selected media access"
            }
            chosen
        }
        return Item(id, uri, name, mime, size, captureDate)
    }

    fun thumbnailJpeg(uri: Uri, edge: Int = 160): ByteArray {
        val loaded = try {
            context.contentResolver.loadThumbnail(uri, Size(edge, edge), null)
        } catch (_: Exception) {
            return byteArrayOf()
        }
        // Providers may return a larger image than requested. Enforce the wire
        // limit ourselves while preserving the original aspect ratio.
        val longest = maxOf(loaded.width, loaded.height)
        val bitmap = if (longest > edge) {
            Bitmap.createScaledBitmap(loaded,
                maxOf(1, loaded.width * edge / longest),
                maxOf(1, loaded.height * edge / longest), true).also { loaded.recycle() }
        } else loaded
        try {
            for (quality in listOf(90, 80, 65, 50, 35)) {
                val bytes = ByteArrayOutputStream()
                if (bitmap.compress(Bitmap.CompressFormat.JPEG, quality, bytes)
                    && bytes.size() <= 32768) return bytes.toByteArray()
            }
            return byteArrayOf()
        } finally { bitmap.recycle() }
    }

    fun pendingDesktopClear(): Boolean = context.getSharedPreferences(
        "selected_media_catalog_v1", Context.MODE_PRIVATE)
        .getBoolean("pending_clear", false)

    fun selectedCount(): Int = synchronized(prefsLock) {
        val prefs = context.getSharedPreferences("selected_media_catalog_v1",
            Context.MODE_PRIVATE)
        JSONObject(prefs.getString("items", "{}") ?: "{}").length()
    }

    fun uriForAsset(assetId: String): Uri? = synchronized(prefsLock) {
        val prefs = context.getSharedPreferences("selected_media_catalog_v1",
            Context.MODE_PRIVATE)
        val records = JSONObject(prefs.getString("items", "{}") ?: "{}")
        val uriText = records.keys().asSequence().firstOrNull {
            records.optString(it) == assetId
        } ?: return@synchronized null
        val uri = Uri.parse(uriText)
        if (context.contentResolver.persistedUriPermissions.any {
            it.uri == uri && it.isReadPermission
        }) uri else null
    }

    fun markDesktopCleared() {
        synchronized(prefsLock) {
            check(context.getSharedPreferences("selected_media_catalog_v1",
                Context.MODE_PRIVATE).edit().putBoolean("pending_clear", false).commit()) {
                "Cannot save selected media clear state"
            }
        }
    }

    fun clearLocalAccess(): Int = synchronized(prefsLock) {
        val prefs = context.getSharedPreferences("selected_media_catalog_v1",
            Context.MODE_PRIVATE)
        val records = JSONObject(prefs.getString("items", "{}") ?: "{}")
        val uris = records.keys().asSequence().toList()
        val held = context.contentResolver.persistedUriPermissions
            .filter { it.isReadPermission }.map { it.uri.toString() }.toSet()
        for (uri in uris) {
            if (uri in held) {
                try {
                    context.contentResolver.releasePersistableUriPermission(
                        Uri.parse(uri), Intent.FLAG_GRANT_READ_URI_PERMISSION)
                } catch (_: SecurityException) {
                    // Android may revoke a grant between enumeration and release.
                }
            }
        }
        check(prefs.edit().putString("items", "{}")
            .putBoolean("pending_clear", true).commit()) {
            "Cannot save selected media clear state"
        }
        uris.size
    }

    companion object {
        val syncLock = Any()
        private val prefsLock = Any()
    }
}
