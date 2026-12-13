package org.linkdeck.app.pairing

import android.Manifest
import android.content.ContentUris
import android.content.Context
import android.content.pm.PackageManager
import android.net.Uri
import android.os.Build
import android.provider.MediaStore
import java.time.Instant
import java.time.LocalDate
import java.time.ZoneId
import java.nio.ByteBuffer
import java.security.MessageDigest
import java.util.UUID

/** MediaStore exposes exactly the photos and videos allowed by Android's current grant. */
class PhoneMediaLibrary(private val context: Context) {
    private val preferences = context.getSharedPreferences("phone_media_library_v1",
        Context.MODE_PRIVATE)

    var enabled: Boolean
        get() = preferences.getBoolean("enabled", false)
        set(value) { check(preferences.edit().putBoolean("enabled", value).commit()) }

    internal fun permissions(): Array<String> =
        if (Build.VERSION.SDK_INT >= 34) arrayOf(
            Manifest.permission.READ_MEDIA_IMAGES,
            Manifest.permission.READ_MEDIA_VIDEO,
            Manifest.permission.READ_MEDIA_VISUAL_USER_SELECTED,
        ) else if (Build.VERSION.SDK_INT >= 33) arrayOf(
            Manifest.permission.READ_MEDIA_IMAGES, Manifest.permission.READ_MEDIA_VIDEO,
        ) else arrayOf(Manifest.permission.READ_EXTERNAL_STORAGE)

    fun hasAccess(): Boolean = permissions().any {
        context.checkSelfPermission(it) == PackageManager.PERMISSION_GRANTED
    }

    private fun canReadType(permission: String): Boolean =
        if (Build.VERSION.SDK_INT < 33) hasAccess()
        else context.checkSelfPermission(permission) == PackageManager.PERMISSION_GRANTED
            || (Build.VERSION.SDK_INT >= 34 && context.checkSelfPermission(
                Manifest.permission.READ_MEDIA_VISUAL_USER_SELECTED)
                == PackageManager.PERMISSION_GRANTED)

    fun changeToken(): String {
        if (!enabled || !hasAccess()) return "off"
        val grants = listOf(
            canReadType(Manifest.permission.READ_MEDIA_IMAGES),
            canReadType(Manifest.permission.READ_MEDIA_VIDEO),
            Build.VERSION.SDK_INT >= 34 && context.checkSelfPermission(
                Manifest.permission.READ_MEDIA_VISUAL_USER_SELECTED)
                == PackageManager.PERMISSION_GRANTED,
        ).joinToString("") { if (it) "1" else "0" }
        if (Build.VERSION.SDK_INT < 30) return "api29:$grants:${System.currentTimeMillis()}"
        val volumes = MediaStore.getExternalVolumeNames(context).sorted()
        return grants + volumes.joinToString("|") { volume ->
            "$volume:${MediaStore.getVersion(context, volume)}:" +
                MediaStore.getGeneration(context, volume)
        }
    }

    fun forEachAccessibleItem(visit: (SelectedMediaCatalog.Item) -> Unit): Int {
        if (!enabled || !hasAccess()) return 0
        var count = 0
        for (volume in MediaStore.getExternalVolumeNames(context).sorted()) {
            for (kind in 1..2) {
                if (kind == 1 && !canReadType(Manifest.permission.READ_MEDIA_IMAGES)
                    || kind == 2 && !canReadType(Manifest.permission.READ_MEDIA_VIDEO)) continue
                val collection = if (kind == 1) MediaStore.Images.Media.getContentUri(volume)
                    else MediaStore.Video.Media.getContentUri(volume)
                val namespace = volumeNamespace(volume, kind)
                val columns = arrayOf(MediaStore.MediaColumns._ID,
                    MediaStore.MediaColumns.DISPLAY_NAME, MediaStore.MediaColumns.MIME_TYPE,
                    MediaStore.MediaColumns.SIZE, MediaStore.MediaColumns.DATE_TAKEN, MediaStore.MediaColumns.DATE_ADDED)
                val cursor = context.contentResolver.query(collection, columns, null, null,
                    "${MediaStore.MediaColumns._ID} DESC")
                    ?: error("Android media library is unavailable")
                cursor.use {
                    while (cursor.moveToNext()) {
                        val rowId = cursor.getLong(0)
                        val name = safeName(cursor.getString(1) ?: "phone-media")
                        val mime = cursor.getString(2) ?: continue
                        val size = if (cursor.isNull(3)) 0L else cursor.getLong(3)
                        if ((kind == 1 && !mime.startsWith("image/"))
                            || (kind == 2 && !mime.startsWith("video/"))
                            || size !in 0..100_000_000_000L) continue
                        val taken = if (!cursor.isNull(4) && cursor.getLong(4) > 0) cursor.getLong(4)
                            else if (!cursor.isNull(5)) cursor.getLong(5) * 1000 else 0L
                        val date = if (taken > 0) runCatching {
                            Instant.ofEpochMilli(taken).atZone(ZoneId.systemDefault())
                                .toLocalDate()
                        }.getOrNull() else null
                        val captureDate = date?.takeIf {
                            it.year >= 2000 && !it.isAfter(LocalDate.now().plusDays(1))
                        }?.toString() ?: ""
                        val uri = ContentUris.withAppendedId(collection, rowId)
                        visit(SelectedMediaCatalog.Item(UUID(namespace, rowId).toString(), uri,
                            name, mime, size, captureDate))
                        count++
                    }
                }
            }
        }
        return count
    }

    fun uriForAsset(assetId: String): Uri? {
        if (!enabled || !hasAccess()) return null
        val id = runCatching { UUID.fromString(assetId) }.getOrNull() ?: return null
        for (volume in MediaStore.getExternalVolumeNames(context)) {
            if (canReadType(Manifest.permission.READ_MEDIA_IMAGES)
                && id.mostSignificantBits == volumeNamespace(volume, 1))
                return ContentUris.withAppendedId(
                    MediaStore.Images.Media.getContentUri(volume), id.leastSignificantBits)
            if (canReadType(Manifest.permission.READ_MEDIA_VIDEO)
                && id.mostSignificantBits == volumeNamespace(volume, 2))
                return ContentUris.withAppendedId(
                    MediaStore.Video.Media.getContentUri(volume), id.leastSignificantBits)
        }
        return null
    }

    private fun volumeNamespace(volume: String, kind: Int): Long {
        val bytes = MessageDigest.getInstance("SHA-256").digest(
            "linkdeck-media-v1:$volume:$kind".toByteArray(Charsets.UTF_8))
        return ByteBuffer.wrap(bytes).getLong()
    }

    private fun safeName(value: String): String {
        var name = value.replace(Regex("[\\\\/\\p{Cntrl}]"), "_")
            .trim().ifEmpty { "phone-media" }
        while (name.toByteArray(Charsets.UTF_8).size > 240)
            name = name.dropLast(1)
        return if (name == "." || name == "..") "phone-media" else name
    }
}
