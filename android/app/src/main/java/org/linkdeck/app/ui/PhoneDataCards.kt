package org.linkdeck.app.ui

import android.Manifest
import android.content.Intent
import android.content.pm.PackageManager
import android.net.Uri
import android.os.Build
import android.provider.Settings
import android.view.View
import android.widget.Button
import android.widget.LinearLayout
import android.widget.TextView
import org.linkdeck.app.pairing.PhoneMediaLibrary
import org.linkdeck.app.pairing.PhonePeople

/** Photo sharing: Android's permission prompt decides all or selected photos. */
internal class PhotosCard(private val host: ScreenHost) {
    private val context = host.activity
    val card: LinearLayout = AppStyle.card(context, "Photos on PC")
    private val accessStatus = TextView(context)
    private val stopButton = Button(context).apply {
        text = "Turn off"
        contentDescription = "Stop showing photos on PC"
        tag = AppStyle.INLINE_ACTION_TAG
        setOnClickListener {
            PhoneMediaLibrary(context).enabled = false
            host.refreshPhoneDataControls()
            host.showStatus("Photo sharing stopped; PC updates when connected")
            host.requestPhoneDataSync()
        }
    }
    private val allowButton = Button(context).apply {
        text = "Allow photos on PC"
        setOnClickListener {
            if (host.trustedStore.current() == null) {
                host.showStatus("Pair a desktop first")
                return@setOnClickListener
            }
            val permissions = if (Build.VERSION.SDK_INT >= 34) arrayOf(
                Manifest.permission.READ_MEDIA_IMAGES,
                Manifest.permission.READ_MEDIA_VIDEO,
                Manifest.permission.READ_MEDIA_VISUAL_USER_SELECTED,
            ) else if (Build.VERSION.SDK_INT >= 33) arrayOf(
                Manifest.permission.READ_MEDIA_IMAGES,
                Manifest.permission.READ_MEDIA_VIDEO,
            ) else arrayOf(Manifest.permission.READ_EXTERNAL_STORAGE)
            host.activity.requestPermissions(permissions, RequestCodes.MEDIA_PERMISSION)
        }
    }
    private val settingsButton = Button(context).apply {
        text = "Change photo access in Android settings"
        setOnClickListener {
            context.startActivity(Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS,
                Uri.parse("package:${context.packageName}")))
        }
    }

    init {
        card.addView(TextView(context).apply {
            text = "Choose all or selected photos in Android. Your PC shows previews, and originals stay on your phone."
        })
        card.addView(AppStyle.accessRow(accessStatus, stopButton))
        card.addView(allowButton)
        card.addView(settingsButton)
    }

    fun update() {
        val library = PhoneMediaLibrary(context)
        val enabled = library.enabled
        val granted = library.hasAccess()
        accessStatus.text = accessLabel(library)
        allowButton.visibility = if (!enabled || !granted) View.VISIBLE else View.GONE
        settingsButton.visibility = if (enabled && granted) View.VISIBLE else View.GONE
        stopButton.visibility = if (enabled) View.VISIBLE else View.GONE
    }

    private fun granted(permission: String): Boolean =
        context.checkSelfPermission(permission) == PackageManager.PERMISSION_GRANTED

    private fun accessLabel(library: PhoneMediaLibrary): String {
        if (!library.enabled) return "Photo sharing is off"
        if (!library.hasAccess()) return "Photo permission removed in Android settings"
        if (Build.VERSION.SDK_INT < 33)
            return "All photos and videos can appear on PC"
        val images = granted(Manifest.permission.READ_MEDIA_IMAGES)
        val videos = granted(Manifest.permission.READ_MEDIA_VIDEO)
        return when {
            images && videos -> "All photos and videos can appear on PC"
            Build.VERSION.SDK_INT >= 34
                && granted(Manifest.permission.READ_MEDIA_VISUAL_USER_SELECTED) ->
                "Only photos and videos selected in Android can appear on PC"
            images -> "All photos can appear on PC"
            else -> "All videos can appear on PC"
        }
    }
}

/** Contact and recent-call sharing, each behind its own Android permission. */
internal class PeopleCard(private val host: ScreenHost) {
    private val context = host.activity
    val card: LinearLayout = AppStyle.card(context, "Contacts and recent calls")
    private val contactsStatus = TextView(context)
    private val callsStatus = TextView(context)
    private val contactsStopButton = Button(context).apply {
        text = "Turn off"
        contentDescription = "Stop sharing contacts with PC"
        tag = AppStyle.INLINE_ACTION_TAG
        setOnClickListener {
            PhonePeople(context).contactsEnabled = false
            host.refreshPhoneDataControls()
            host.showStatus("Contact sharing stopped; PC updates when connected")
            host.requestPhoneDataSync()
        }
    }
    private val contactsAllowButton = Button(context).apply {
        text = "Allow contacts on PC"
        setOnClickListener {
            requestWhenPaired(Manifest.permission.READ_CONTACTS, RequestCodes.CONTACTS_PERMISSION)
        }
    }
    private val callsStopButton = Button(context).apply {
        text = "Turn off"
        contentDescription = "Stop sharing recent calls with PC"
        tag = AppStyle.INLINE_ACTION_TAG
        setOnClickListener {
            PhonePeople(context).callsEnabled = false
            host.refreshPhoneDataControls()
            host.showStatus("Recent call sharing stopped; PC updates when connected")
            host.requestPhoneDataSync()
        }
    }
    private val callsAllowButton = Button(context).apply {
        text = "Allow recent calls on PC"
        setOnClickListener {
            requestWhenPaired(Manifest.permission.READ_CALL_LOG, RequestCodes.CALLS_PERMISSION)
        }
    }

    init {
        card.addView(TextView(context).apply {
            text = "Choose which information can appear on your PC."
        })
        card.addView(AppStyle.accessRow(contactsStatus, contactsStopButton))
        card.addView(contactsAllowButton)
        card.addView(AppStyle.accessRow(callsStatus, callsStopButton))
        card.addView(callsAllowButton)
    }

    fun update() {
        val people = PhonePeople(context)
        val contactsGranted = people.canReadContacts()
        val callsGranted = people.canReadCalls()
        contactsStatus.text = if (people.contactsEnabled && contactsGranted)
            "Contacts can appear on PC"
        else if (people.contactsEnabled) "Contact permission removed in Android settings"
        else "Contact sharing is off"
        callsStatus.text = if (people.callsEnabled && callsGranted)
            "Recent calls can appear on PC"
        else if (people.callsEnabled) "Call permission removed in Android settings"
        else "Recent call sharing is off"
        contactsAllowButton.visibility = if (!people.contactsEnabled || !contactsGranted)
            View.VISIBLE else View.GONE
        callsAllowButton.visibility = if (!people.callsEnabled || !callsGranted)
            View.VISIBLE else View.GONE
        contactsStopButton.visibility = if (people.contactsEnabled) View.VISIBLE else View.GONE
        callsStopButton.visibility = if (people.callsEnabled) View.VISIBLE else View.GONE
    }

    private fun requestWhenPaired(permission: String, requestCode: Int) {
        if (host.trustedStore.current() == null) {
            host.showStatus("Pair a desktop first")
            return
        }
        host.activity.requestPermissions(arrayOf(permission), requestCode)
    }
}
