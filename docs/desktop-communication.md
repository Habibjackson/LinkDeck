# Calls, SMS, and notification icons

Hover a recent-call or contact row, or focus it with the keyboard, to reveal
Call and Message. Call dials directly, connecting the selected Bluetooth phone
first if needed. Contacts with multiple numbers open the inline dialer to choose
one. Message opens an SMS composer in the main detail pane; only Send SMS sends
it. Drafts remain in memory per phone and recipient until the app exits.

Incoming and outgoing calls appear in a separate, draggable, always-on-top
window. It stays visible when the main window is hidden or minimized and closes
when no calls remain. It shows the caller's name, number, contact thumbnail,
call state, and elapsed connected time. Unknown or ambiguous contacts use an
initials/avatar fallback. Contact thumbnails sync only with the existing Android
Contacts permission; matching uses exact normalized numbers, without guessing
from a number suffix.

## Bluetooth setup

Pair the phone in the PC's Bluetooth settings and select it in the LinkDeck
inline connection selector. Choose Connect phone, and allow the phone's access
prompt if one appears. Wi-Fi pairing and Bluetooth pairing are separate.

Calls need a PipeWire installation exposing `org.pipewire.Telephony` on the
user session bus, with the phone's HFP gateway available. `pipewire-bin` provides
the audio routing tools. Dial and Answer request PC audio when the call becomes
active; incoming calls answered elsewhere do not automatically open the PC
microphone. Choose the PC microphone and speakers in system sound settings.
Mute PC mic stops only LinkDeck's microphone route; the caller stays audible
and other applications' microphones are unchanged. Switching to the phone stops
both app routes, rejects new SCO audio for that gateway, and suspends that phone's
PipeWire HFP call nodes while retaining call control. The UI confirms the transport
is idle; otherwise it asks for selection in the phone's call-audio menu. Use PC
audio restores SCO and the routes. The previous mute selection is retained when
switching back to the PC, and reset after the call. Ending a call or losing the
phone stops the routes and restores the gateway audio policy.
**Settings → Call audio → Lower other sounds during PC calls** is enabled
by default. While LinkDeck plays an active call through the PC, it reduces
other running PipeWire playback streams to a quarter of their original
amplitude. New streams are checked every second. The master volume, microphone,
call routes and streams marked as alarms or accessibility audio are excluded.
LinkDeck restores the stream gain on hold, phone handoff, call end, disabling the
option or normal exit. It leaves a manually changed gain alone. The feature
requires both `pw-dump` and `pw-cli` from `pipewire-bin`.

Call control follows the [PipeWire telephony API](https://gitlab.freedesktop.org/pipewire/pipewire/-/blob/master/spa/plugins/bluez5/README-Telephony.md).

While LinkDeck is running, the selected Bluetooth phone uses **calls-only audio**.
If its A2DP media channel connects, LinkDeck disconnects that profile and checks
again on Bluetooth changes and reconnects. HFP calling, messaging, and other
Bluetooth devices remain connected. Music, videos, and general phone sounds
keep using the phone's other outputs. The sidebar's **Playback controls** only
control media playing on the phone; they do not stream its audio to the PC.
Call routes accept only that phone's HFP audio nodes and cannot fall back to a
media device when a call endpoint disappears. If Bluetooth refuses the media
disconnect, the inline status explains how to disable **Media audio** for this
PC on the phone while leaving **Calls** enabled. This phone setting also keeps
media on the phone when LinkDeck is closed.

SMS needs `bluez-obexd` and a phone that exposes the Message Access Profile.
LinkDeck submits a UTF-8 bMessage to the phone's outbox through
[BlueZ's OBEX API](https://bluez.readthedocs.io/en/latest/obex-api/). A completed
transfer means the phone accepted the message for delivery, not that the
recipient received it. The app never automatically retries a message; if the
connection fails or confirmation times out, check the phone's outbox before
retrying. SMS history, incoming conversation sync, RCS, and MMS composition are
not implemented.

## Notification presentation

For apps the user has enabled in Android's forwarding settings, LinkDeck sends
the app label and a 64×64 PNG icon alongside the title and body. Android's
[package visibility declarations](https://developer.android.com/training/package-visibility/declaring)
allow resolving launcher-app labels and icons. No installed-app inventory is
sent to the PC. Unavailable icons use a fallback.

Native desktop alerts include these details using the
[desktop notification specification](https://specifications.freedesktop.org/notification/latest-single/).
Bodies are escaped for markup, and icon files live in a private temporary
directory. Snapshot reconciliation updates the app without replaying old
notifications as new alerts. Live updates that only refresh the app label,
icon, action tokens or posting time also stay silent for an active notification.
A new notification or changed title or message can still trigger an alert.

## Verification on 2026-11-01

- Samsung SM-M536B / Android 16: installed the debug APK over ADB and confirmed
  a live paired connection; all 18 forwarded notifications included icons.
- Ubuntu 26.04, PipeWire 1.6.2, BlueZ 5.85: HFP gateway connected, MAP session
  opened, and both panels displayed readiness.
- Private D-Bus tests simulate dialing, answering, hanging up, and SMS submission,
  including connection failure, cancellation, mute, audio switching, cleanup, and disconnection. Fake audio executables ensure they never place calls, send SMS to
  recipients, or activate real microphones.
- Real cellular audio quality, handset audio handoff, carrier SMS delivery, multi-SIM routing, phone
  reconnect during a call, and other phone models remain unverified.

## Calls-only audio verification on 2026-11-11

- On the paired Samsung SM-M536B, the PC's media connection was removed while
  its HFP call gateway remained available. An intentional A2DP reconnection was
  detected and disconnected by the running app in 0.66 seconds. Android's ADB
  diagnostics then showed A2DP disconnected and the headset/call profile still
  connected. No LinkDeck microphone or speaker route ran while idle.
- All 11 desktop test suites and QML lint passed. New private D-Bus cases cover
  media reconnects, bounded retries, useful failure status, and late replies
  after switching phones. Audio simulations verify that A2DP/other-phone nodes
  are never selected or suspended and that both call routes disable fallback.
- No actual call or SMS was made during this check; the real call-audio and
  handset-handoff limitations listed above still apply.

## Contacts dialer and phone wallpaper

Contacts opens the dialer immediately, including when returning from a message
composer on the same tab. Typing two or more digits searches all synced contact
numbers, independently of the contact-list search. Formatting is ignored, exact
matches sort first, and a unique complete number displays its saved name and
photo above the keypad. Partial or shared numbers remain explicit suggestions;
choosing one fills that specific number. Clearing or editing the number removes
an outdated identity, and delayed searches cannot overwrite a newer query.
Call and Message remain visible beneath the scrollable dialer. Without the
background service, suggestions use only contacts already cached by the UI.

Android now prefers each contact's saved display photo, downsampling it into a
bounded circular preview (up to 192×192, 32 KiB). Contacts without a photo retain
initials. No generated or unrelated image is substituted.

The top-left phone preview now reads the phone's synced wallpaper and no longer
opens a desktop file picker. In the Android app, enable **Sync wallpaper to my
paired PC** and use **Allow wallpaper access**. On Android 13+, the OS requires
**All files access** for the actual wallpaper; LinkDeck uses this permission only
for the wallpaper preview, with existing photo-library permission checks retained.
The preview updates within about 30 seconds while connected, remains available
from the last sync while offline, and is cleared when sync is disabled or access
is revoked. Live wallpapers have an explicit unavailable state.

### Verification on 2026-11-12

- Desktop build, QML lint, and all 11 desktop test suites passed. Regression
  checks cover formatted numbers beyond the first contact page, ambiguous
  matches, stale search replies, and invalid wallpaper payloads.
- An isolated UI check exercised the Contacts tab, returning from the composer,
  typed suggestions, a matching photo, clearing the number, and the fixed Call
  and Message controls at 1180×620 in light and dark themes.
- The Android build and all 9 unit tests passed. The APK was installed over ADB
  on the paired Samsung SM-M536B without clearing app data. The live connection
  retained 257 contacts and 41 saved photos, including new 192×192 previews.
  A live dialer lookup returned the corresponding saved photo. No call or SMS
  was placed.
- After the phone owner enabled wallpaper sync and approved Android access,
  the live connection delivered a 230×511 JPEG of the actual wallpaper. The
  desktop's top-left phone preview displayed it successfully. Protocol tests
  also verify valid images, malformed images, and clearing after access loss.
