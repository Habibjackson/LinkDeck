package org.linkdeck.app.ui

import android.Manifest
import android.content.ActivityNotFoundException
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.net.Uri
import android.os.Build
import android.provider.Settings
import android.view.View
import android.widget.Button
import androidx.core.content.edit
import org.linkdeck.app.R
import org.linkdeck.app.pairing.PhoneMediaLibrary
import org.linkdeck.app.pairing.PhonePeople
import org.linkdeck.app.pairing.SelectedMediaCatalog

internal class PhoneDataCards(private val host: ScreenHost) {
    private val context = host.activity
    private val library = PhoneMediaLibrary(context)
    private val people = PhonePeople(context)
    private val denials = context.getSharedPreferences("phone_data_denials", Context.MODE_PRIVATE)

    private val features = listOf(
        Feature(context.getString(R.string.phone_data_media_title), context.getString(R.string.phone_data_media_name), RequestCodes.MEDIA_PERMISSION,
            if (Build.VERSION.SDK_INT >= 34) context.getString(R.string.phone_data_select_media)
            else context.getString(R.string.phone_data_media_info),
            library.permissions(), library::enabled, library::hasAccess, ::photoScope),
        Feature(context.getString(R.string.phone_data_contacts_title), context.getString(R.string.phone_data_contacts_name), RequestCodes.CONTACTS_PERMISSION,
            context.getString(R.string.phone_data_contacts_info),
            arrayOf(Manifest.permission.READ_CONTACTS), people::contactsEnabled, people::canReadContacts),
        Feature(context.getString(R.string.phone_data_calls_title), context.getString(R.string.phone_data_calls_name), RequestCodes.CALLS_PERMISSION,
            context.getString(R.string.phone_data_calls_info),
            arrayOf(Manifest.permission.READ_CALL_LOG), people::callsEnabled, people::canReadCalls),
    )

    val cards = features.map { it.card }.toTypedArray()

    fun update() = features.forEach { it.update() }

    fun permissionResult(code: Int) {
        val feature = features.first { it.code == code }
        val granted = feature.hasAccess()
        denials.edit { putBoolean(feature.key, !granted) }
        if (granted && host.trustedStore.current() != null) feature.share(true)
        else feature.update()
    }

    private fun photoScope(): String {
        fun granted(permission: String) =
            context.checkSelfPermission(permission) == PackageManager.PERMISSION_GRANTED
        if (Build.VERSION.SDK_INT < 33) return context.getString(R.string.phone_data_all_media)
        val images = granted(Manifest.permission.READ_MEDIA_IMAGES)
        val videos = granted(Manifest.permission.READ_MEDIA_VIDEO)
        val selected = Build.VERSION.SDK_INT >= 34 &&
            granted(Manifest.permission.READ_MEDIA_VISUAL_USER_SELECTED)
        return when {
            images && videos -> context.getString(R.string.phone_data_all_media)
            images && selected -> context.getString(R.string.phone_data_some_videos)
            videos && selected -> context.getString(R.string.phone_data_some_photos)
            images -> context.getString(R.string.phone_data_all_photos)
            videos -> context.getString(R.string.phone_data_all_videos)
            else -> context.getString(R.string.phone_data_selected)
        }
    }

    private inner class Feature(
        title: String,
        private val name: String,
        val code: Int,
        description: String,
        private val permissions: Array<String>,
        private val enabled: kotlin.reflect.KMutableProperty0<Boolean>,
        val hasAccess: () -> Boolean,
        private val scope: (() -> String)? = null,
    ) {
        val key = "denied_$code"
        private val status = AppStyle.label(context).apply {
            accessibilityLiveRegion = View.ACCESSIBILITY_LIVE_REGION_POLITE
            setPadding(0, AppStyle.dp(context, 8), 0, 0)
        }
        private val stop = Button(context).apply {
            text = context.getString(R.string.phone_data_turn_off)
            contentDescription = context.getString(R.string.phone_data_stop_description, name)
            tag = AppStyle.INLINE_ACTION_TAG
            setOnClickListener { share(false) }
        }
        private val allow = Button(context).apply {
            setOnClickListener {
                host.showStatus("")
                when {
                    host.trustedStore.current() == null -> host.showStatus(context.getString(R.string.phone_data_pair_first))
                    hasAccess() -> share(true)
                    else -> host.activity.requestPermissions(permissions, code)
                }
            }
        }
        private val settings = Button(context).apply {
            text = context.getString(R.string.phone_data_settings)
            contentDescription = context.getString(R.string.phone_data_settings_description, name)
            setOnClickListener {
                try {
                    context.startActivity(Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS,
                        Uri.fromParts("package", context.packageName, null)))
                } catch (_: ActivityNotFoundException) {
                    host.showStatus(context.getString(R.string.phone_data_settings_route))
                }
            }
        }
        val card = AppStyle.card(context, title).apply {
            addView(AppStyle.label(context, description))
            addView(AppStyle.accessRow(status, stop))
            addView(allow)
            addView(settings)
        }

        fun share(value: Boolean) {
            if (value && code == RequestCodes.MEDIA_PERMISSION) {
                // The grant may cover a different set of photos than before.
                synchronized(SelectedMediaCatalog.syncLock) {
                    SelectedMediaCatalog(context).clearLocalAccess()
                }
            }
            enabled.set(value)
            update()
            host.showStatus(if (value) context.getString(R.string.phone_data_sharing_feedback, name)
                else context.getString(R.string.phone_data_stopped, name))
            host.requestPhoneDataSync()
        }

        fun update() {
            val sharing = enabled.get()
            val granted = hasAccess()
            val denied = denials.getBoolean(key, false)
            if (granted && denied) denials.edit { remove(key) }
            val state = SharingState.from(sharing, granted, denied)
            status.text = when (state) {
                SharingState.OFF -> context.getString(R.string.phone_data_off)
                SharingState.DENIED -> context.getString(R.string.phone_data_declined)
                SharingState.READY -> if (scope != null) context.getString(R.string.phone_data_ready_media, scope())
                    else context.getString(R.string.phone_data_ready)
                SharingState.PAUSED -> context.getString(R.string.phone_data_paused)
                SharingState.SHARING -> if (scope != null) context.getString(R.string.phone_data_sharing_media, scope())
                    else context.getString(R.string.phone_data_sharing)
            }
            allow.text = when (state) {
                SharingState.READY -> context.getString(R.string.phone_data_share, name)
                SharingState.DENIED, SharingState.PAUSED -> context.getString(R.string.phone_data_retry, name)
                else -> context.getString(R.string.phone_data_allow, name)
            }
            stop.visibility = if (sharing) View.VISIBLE else View.GONE
            allow.visibility = if (state == SharingState.SHARING) View.GONE else View.VISIBLE
            settings.visibility = if (state.showSettings(scope != null)) View.VISIBLE else View.GONE
        }
    }
}
