package org.linkdeck.app.connection

import android.app.NotificationManager
import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.media.AudioAttributes
import android.media.AudioManager
import android.media.MediaMetadata
import android.media.Ringtone
import android.media.RingtoneManager
import android.media.session.MediaSessionManager
import android.media.session.PlaybackState
import android.os.BatteryManager
import android.os.Build
import android.os.Handler
import android.os.Looper
import org.json.JSONObject
import org.linkdeck.app.notifications.LinkDeckNotificationListener

/** Only the authenticated foreground connection can invoke these controls. */
class PhoneControls(private val context: Context) {
    private val audio = context.getSystemService(AudioManager::class.java)
    private val notifications = context.getSystemService(NotificationManager::class.java)
    private val sessions = context.getSystemService(MediaSessionManager::class.java)
    private val preferences = context.getSharedPreferences("phone-controls", Context.MODE_PRIVATE)
    private val handler = Handler(Looper.getMainLooper())
    private var ringtone: Ringtone? = null
    private val stopRing = Runnable { stopRinging() }
    private val results = LinkedHashMap<String, String>()
    private val wallpaper = PhoneWallpaper(context)

    private fun controllers() = runCatching {
        sessions.getActiveSessions(ComponentName(context, LinkDeckNotificationListener::class.java))
    }.getOrDefault(emptyList())

    @Synchronized fun status(): JSONObject {
        val battery = context.registerReceiver(null, IntentFilter(Intent.ACTION_BATTERY_CHANGED))
        val level = battery?.getIntExtra(BatteryManager.EXTRA_LEVEL, -1) ?: -1
        val scale = battery?.getIntExtra(BatteryManager.EXTRA_SCALE, 100) ?: 100
        val filter = notifications.currentInterruptionFilter
        val dnd = filter != NotificationManager.INTERRUPTION_FILTER_ALL
            && filter != NotificationManager.INTERRUPTION_FILTER_UNKNOWN
        val mediaEnabled = preferences.getBoolean("mediaEnabled", false)
        val mediaAccess = notifications.isNotificationListenerAccessGranted(
            ComponentName(context, LinkDeckNotificationListener::class.java))
        val players = if (mediaEnabled && mediaAccess) controllers() else emptyList()
        val player = players.firstOrNull { it.playbackState?.state == PlaybackState.STATE_PLAYING }
            ?: players.firstOrNull()
        val preview = wallpaper.preview()
        return JSONObject().put("battery", if (level >= 0 && scale > 0) level * 100 / scale else -1)
            .put("dnd", dnd)
            .put("dndOwned", if (Build.VERSION.SDK_INT >= 35)
                preferences.getBoolean("dndOwned", false) && dnd else dnd)
            .put("policyAccess", notifications.isNotificationPolicyAccessGranted)
            .put("sound", when (audio.ringerMode) {
                AudioManager.RINGER_MODE_SILENT -> "silent"
                AudioManager.RINGER_MODE_VIBRATE -> "vibrate"
                else -> "normal"
            })
            .put("mediaEnabled", mediaEnabled).put("mediaAccess", mediaAccess)
            .put("mediaActive", player != null)
            .put("mediaPlaying", player?.playbackState?.state == PlaybackState.STATE_PLAYING)
            .put("mediaTitle", player?.metadata?.getString(MediaMetadata.METADATA_KEY_TITLE)?.take(160) ?: "")
            .put("mediaArtist", player?.metadata?.getString(MediaMetadata.METADATA_KEY_ARTIST)?.take(160) ?: "")
            .put("ringing", ringtone?.isPlaying == true)
            .put("wallpaperState", preview.state).put("wallpaperJpeg", preview.jpeg)
    }

    @Synchronized fun execute(command: JSONObject): String {
        val id = command.getString("id")
        results[id]?.let { return it }
        val value = command.getString("value")
        val result = try {
            when (command.getString("action")) {
                "dnd" -> {
                    require(value == "on" || value == "off")
                    check(notifications.isNotificationPolicyAccessGranted) {
                        "Allow Do Not Disturb access in LinkDeck on your phone."
                    }
                    notifications.setInterruptionFilter(if (value == "on")
                        NotificationManager.INTERRUPTION_FILTER_PRIORITY else NotificationManager.INTERRUPTION_FILTER_ALL)
                    preferences.edit().putBoolean("dndOwned", value == "on").apply()
                }
                "sound" -> {
                    val mode = when (value) {
                        "normal" -> AudioManager.RINGER_MODE_NORMAL
                        "vibrate" -> AudioManager.RINGER_MODE_VIBRATE
                        "silent" -> AudioManager.RINGER_MODE_SILENT
                        else -> error("Unknown sound profile")
                    }
                    audio.ringerMode = mode
                    check(audio.ringerMode == mode) { "This sound profile is unavailable on your phone." }
                }
                "media" -> {
                    require(value == "on" || value == "off")
                    if (value == "on") check(notifications.isNotificationListenerAccessGranted(
                        ComponentName(context, LinkDeckNotificationListener::class.java))) {
                        "Allow notification access in LinkDeck on your phone to control media."
                    }
                    preferences.edit().putBoolean("mediaEnabled", value == "on").apply()
                }
                "playback" -> {
                    check(preferences.getBoolean("mediaEnabled", false)) { "Enable media controls first." }
                    val players = controllers()
                    val player = players.firstOrNull { it.playbackState?.state == PlaybackState.STATE_PLAYING }
                        ?: players.firstOrNull() ?: error("Start music or a video on your phone first.")
                    when (value) {
                        "play" -> player.transportControls.play()
                        "pause" -> player.transportControls.pause()
                        "next" -> player.transportControls.skipToNext()
                        "previous" -> player.transportControls.skipToPrevious()
                        else -> error("Unknown media action")
                    }
                }
                "ring" -> {
                    require(value == "on" || value == "off")
                    stopRinging()
                    if (value == "on") {
                        check(audio.getStreamVolume(AudioManager.STREAM_ALARM) > 0) {
                            "Turn up the alarm volume on your phone to hear its finder sound."
                        }
                        val tone = RingtoneManager.getRingtone(context,
                            RingtoneManager.getDefaultUri(RingtoneManager.TYPE_ALARM))
                            ?: error("No alarm sound is available on your phone.")
                        tone.audioAttributes = AudioAttributes.Builder()
                            .setUsage(AudioAttributes.USAGE_ALARM)
                            .setContentType(AudioAttributes.CONTENT_TYPE_SONIFICATION).build()
                        tone.isLooping = true
                        tone.volume = 1f
                        ringtone = tone
                        tone.play()
                        handler.postDelayed(stopRing, 30_000)
                    }
                }
                else -> error("Unknown phone control")
            }
            ""
        } catch (_: SecurityException) {
            "Allow Do Not Disturb access in LinkDeck on your phone to change this setting."
        } catch (failure: Exception) {
            failure.message?.take(200) ?: "The phone could not apply this control."
        }
        results[id] = result
        while (results.size > 64) results.remove(results.keys.first())
        return result
    }

    @Synchronized fun stopRinging() {
        handler.removeCallbacks(stopRing)
        ringtone?.stop()
        ringtone = null
    }
}
