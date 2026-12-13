package org.linkdeck.app.ui

/** Android access and the user's choice to share with a PC are independent. */
internal enum class SharingState {
    OFF, DENIED, READY, PAUSED, SHARING;

    fun showSettings(media: Boolean): Boolean = when (this) {
        DENIED, PAUSED -> true
        READY, SHARING -> media
        OFF -> false
    }

    companion object {
        fun from(enabled: Boolean, granted: Boolean, denied: Boolean): SharingState = when {
            enabled && granted -> SHARING
            enabled -> PAUSED
            granted -> READY
            denied -> DENIED
            else -> OFF
        }
    }
}
