package org.linkdeck.app.connection

import android.Manifest
import android.app.WallpaperManager
import android.content.Context
import android.content.pm.PackageManager
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.os.Build
import android.os.Environment
import android.os.SystemClock
import java.io.ByteArrayOutputStream
import java.util.Base64

/** A small preview of the actual system wallpaper, only after explicit opt-in. */
class PhoneWallpaper(private val context: Context) {
    private val preferences = context.getSharedPreferences("phone-wallpaper", Context.MODE_PRIVATE)
    var enabled: Boolean
        get() = preferences.getBoolean("enabled", false)
        set(value) { preferences.edit().putBoolean("enabled", value).apply() }
    fun hasAccess(): Boolean = if (Build.VERSION.SDK_INT >= 33) Environment.isExternalStorageManager()
        else context.checkSelfPermission(Manifest.permission.READ_EXTERNAL_STORAGE) == PackageManager.PERMISSION_GRANTED

    data class Preview(val state: String, val jpeg: String = "")
    private var cached = Preview("off")
    private var checkedAt = 0L

    @Synchronized fun preview(): Preview {
        if (!enabled || !hasAccess()) {
            checkedAt = 0
            cached = Preview(if (enabled) "permission" else "off")
            return cached
        }
        val now = SystemClock.elapsedRealtime()
        if (checkedAt != 0L && now - checkedAt < 30_000) return cached
        checkedAt = now
        cached = try {
            val manager = WallpaperManager.getInstance(context)
            if (manager.wallpaperInfo != null) Preview("live")
            else manager.getWallpaperFile(WallpaperManager.FLAG_SYSTEM)?.use { descriptor ->
                val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
                BitmapFactory.decodeFileDescriptor(descriptor.fileDescriptor, null, bounds)
                check(bounds.outWidth > 0 && bounds.outHeight > 0)
                val options = BitmapFactory.Options().apply {
                    inSampleSize = 1
                    while (bounds.outWidth / inSampleSize > 512 || bounds.outHeight / inSampleSize > 1024) inSampleSize *= 2
                }
                val decoded = BitmapFactory.decodeFileDescriptor(descriptor.fileDescriptor, null, options)
                    ?: error("Wallpaper cannot be decoded")
                try {
                    val ratio = minOf(1f, 256f / decoded.width, 512f / decoded.height)
                    val scaled = Bitmap.createScaledBitmap(decoded, maxOf(1, (decoded.width * ratio).toInt()),
                        maxOf(1, (decoded.height * ratio).toInt()), true)
                    try {
                        val output = ByteArrayOutputStream()
                        for (quality in listOf(82, 65, 45, 25)) {
                            output.reset()
                            scaled.compress(Bitmap.CompressFormat.JPEG, quality, output)
                            if (output.size() <= 24576) break
                        }
                        check(output.size() <= 24576)
                        Preview("ready", Base64.getEncoder().encodeToString(output.toByteArray()))
                    } finally { if (scaled !== decoded) scaled.recycle() }
                } finally { decoded.recycle() }
            } ?: Preview("unavailable")
        } catch (_: SecurityException) { Preview("permission") }
        catch (_: Exception) { Preview("unavailable") }
        return cached
    }
}
