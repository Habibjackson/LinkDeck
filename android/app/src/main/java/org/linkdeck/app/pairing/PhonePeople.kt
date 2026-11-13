package org.linkdeck.app.pairing

import android.Manifest
import android.content.Context
import android.content.ContentUris
import android.content.pm.PackageManager
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.BitmapShader
import android.graphics.Shader
import java.io.ByteArrayOutputStream
import android.provider.CallLog
import android.provider.ContactsContract

class PhonePeople(private val context: Context) {
    data class Contact(val id: String, val name: String, val numbers: List<String>,
        val photoPng: ByteArray = byteArrayOf())
    data class RecentCall(val id: String, val name: String, val number: String,
        val type: String, val atMs: Long)

    private val preferences = context.getSharedPreferences("phone_people_v1",
        Context.MODE_PRIVATE)

    var contactsEnabled: Boolean
        get() = preferences.getBoolean("contacts_enabled", false)
        set(value) { check(preferences.edit().putBoolean("contacts_enabled", value).commit()) }

    var callsEnabled: Boolean
        get() = preferences.getBoolean("calls_enabled", false)
        set(value) { check(preferences.edit().putBoolean("calls_enabled", value).commit()) }

    fun canReadContacts(): Boolean = context.checkSelfPermission(
        Manifest.permission.READ_CONTACTS) == PackageManager.PERMISSION_GRANTED

    fun canReadCalls(): Boolean = context.checkSelfPermission(
        Manifest.permission.READ_CALL_LOG) == PackageManager.PERMISSION_GRANTED

    fun contacts(): List<Contact> {
        if (!contactsEnabled || !canReadContacts()) return emptyList()
        val names = LinkedHashMap<String, String>()
        val contactsCursor = context.contentResolver.query(ContactsContract.Contacts.CONTENT_URI,
            arrayOf(ContactsContract.Contacts._ID,
                ContactsContract.Contacts.DISPLAY_NAME_PRIMARY), null, null,
            "${ContactsContract.Contacts.DISPLAY_NAME_PRIMARY} COLLATE LOCALIZED ASC")
            ?: error("Android contacts are unavailable")
        contactsCursor.use { cursor ->
                while (cursor.moveToNext()) {
                    val id = cursor.getString(0) ?: continue
                    names[id] = cleanText(cursor.getString(1), 256)
                        .ifEmpty { "Unnamed contact" }
                }
            }
        val numbers = HashMap<String, MutableList<String>>()
        val phonesCursor = context.contentResolver.query(
            ContactsContract.CommonDataKinds.Phone.CONTENT_URI,
            arrayOf(ContactsContract.CommonDataKinds.Phone.CONTACT_ID,
                ContactsContract.CommonDataKinds.Phone.NUMBER), null, null, null)
            ?: error("Android phone numbers are unavailable")
        phonesCursor.use { cursor ->
                while (cursor.moveToNext()) {
                    val id = cursor.getString(0) ?: continue
                    if (id !in names) continue
                    val number = cleanText(cursor.getString(1), 64)
                    if (number.isNotEmpty()) {
                        val entry = numbers.getOrPut(id) { mutableListOf() }
                        if (number !in entry && entry.size < 10) entry.add(number)
                    }
                }
            }
        return names.map { (id, name) -> Contact(id, name, numbers[id] ?: emptyList(), thumbnail(id)) }
    }

    private fun thumbnail(id: String): ByteArray = runCatching {
        // Prefer the actual display photo; some providers do not expose a thumbnail.
        // Bound both the encoded input and the decoded image before sending a preview.
        val uri = ContentUris.withAppendedId(ContactsContract.Contacts.CONTENT_URI, id.toLong())
        val bytes = ContactsContract.Contacts.openContactPhotoInputStream(
            context.contentResolver, uri, true)?.use { stream ->
            val output = ByteArrayOutputStream()
            val buffer = ByteArray(4096)
            while (output.size() <= 4 * 1024 * 1024) {
                val count = stream.read(buffer)
                if (count < 0) break
                output.write(buffer, 0, count)
            }
            output.toByteArray()
        }
            ?: return byteArrayOf()
        if (bytes.size > 4 * 1024 * 1024) return byteArrayOf()
        val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
        BitmapFactory.decodeByteArray(bytes, 0, bytes.size, bounds)
        if (bounds.outWidth <= 0 || bounds.outHeight <= 0) return byteArrayOf()
        val options = BitmapFactory.Options().apply {
            inSampleSize = 1
            // Decode slightly larger than the preview so the final resize stays sharp.
            while (bounds.outWidth / inSampleSize > 384 || bounds.outHeight / inSampleSize > 384)
                inSampleSize *= 2
        }
        val decoded = BitmapFactory.decodeByteArray(bytes, 0, bytes.size, options)
            ?: return byteArrayOf()
        val side = minOf(decoded.width, decoded.height)
        val crop = Bitmap.createBitmap(decoded, (decoded.width - side) / 2,
            (decoded.height - side) / 2, side, side)
        val scaled = Bitmap.createScaledBitmap(crop, 192, 192, true)
        val circle = Bitmap.createBitmap(192, 192, Bitmap.Config.ARGB_8888)
        val paint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
            shader = BitmapShader(scaled, Shader.TileMode.CLAMP, Shader.TileMode.CLAMP)
        }
        Canvas(circle).drawCircle(96f, 96f, 96f, paint)
        val output = ByteArrayOutputStream()
        circle.compress(Bitmap.CompressFormat.PNG, 100, output)
        if (output.size() > 32768) {
            output.reset()
            val small = Bitmap.createScaledBitmap(circle, 96, 96, true)
            small.compress(Bitmap.CompressFormat.PNG, 100, output)
            small.recycle()
        }
        for (bitmap in listOf(decoded, crop, scaled, circle).distinct()) bitmap.recycle()
        output.toByteArray().takeIf { it.size <= 32768 } ?: byteArrayOf()
    }.getOrDefault(byteArrayOf())

    fun recentCalls(): List<RecentCall> {
        if (!callsEnabled || !canReadCalls()) return emptyList()
        val result = ArrayList<RecentCall>()
        val cursor = context.contentResolver.query(CallLog.Calls.CONTENT_URI,
            arrayOf(CallLog.Calls._ID, CallLog.Calls.CACHED_NAME,
                CallLog.Calls.NUMBER, CallLog.Calls.TYPE, CallLog.Calls.DATE),
            null, null, "${CallLog.Calls.DATE} DESC")
            ?: error("Android recent calls are unavailable")
        cursor.use { cursor ->
            while (cursor.moveToNext() && result.size < 50) {
                val id = cursor.getString(0) ?: continue
                val name = cleanText(cursor.getString(1), 128)
                val number = cleanText(cursor.getString(2), 64)
                val type = when (cursor.getInt(3)) {
                    CallLog.Calls.INCOMING_TYPE -> "incoming"
                    CallLog.Calls.OUTGOING_TYPE -> "outgoing"
                    CallLog.Calls.MISSED_TYPE -> "missed"
                    else -> "other"
                }
                result.add(RecentCall(id, name, number, type, cursor.getLong(4)))
            }
        }
        return result
    }

    private fun cleanText(value: String?, limit: Int): String =
        value.orEmpty().map { if (Character.isISOControl(it)) ' ' else it }
            .joinToString("").trim().take(limit)
}
