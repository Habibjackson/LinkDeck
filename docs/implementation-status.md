# Implementation status — 2026-11-01

LinkDeck is a working prototype, not a release build. The first physical
Android 16 phone and Ubuntu 26.04 GNOME host have completed these paths:

- Explicit QR/TLS enrollment, certificate pinning, revocation, and reconnect
  after a daemon restart.
- User-initiated text sharing both directions and selected Android
  notification forwarding with removal reconciliation.
- Approved Android-to-Linux file transfer with SHA-256 and conflict-safe names.
  The desktop inbox can be changed or reset in Settings; using an existing
  folder preserves its permissions.
- A selected photo import through Android's system picker into a dated desktop
  folder, with an indexed local gallery and duplicate-hash rejection.
- A permission-scoped desktop browsing catalog for explicitly selected phone
  media, with bounded JPEG thumbnails and paged local display. Originals remain
  on the phone until separately imported. The user selected the 139-byte
  `linkdeck-browse-original-test.png` fixture in Android; the phone's saved
  selection count and desktop catalog both showed one matching item. A
  desktop-requested original import completed into `Pictures/LinkDeck/2026/10`
  and matched the phone SHA-256. That picker-based screen has since been
  replaced by permission-based browsing. The replacement synced photo metadata
  and thumbnails on the physical phone after a fresh pairing; requesting an
  original through the new screen still needs a physical test.
- The desktop can now request a selected image's original into a private,
  expiring preview cache without adding it to imports or transfer history.
  The same physical fixture arrived through a separate preview request with
  matching SHA-256, `0700` cache directory and `0600` file permissions; the
  permanent imported-photo count stayed at two. A TLS loopback test also
  covers request binding, verification, cleanup, and mismatched-asset rejection.
- Desktop-to-Android file delivery through a device-scoped queue, private
  resumable download, SHA-256 verification, pending MediaStore publication,
  read-back verification, and acknowledgement. One generated file was saved
  on the phone with matching SHA-256. The phone has a user-triggered cleanup
  control for incomplete private downloads. The Android client now offers a
  custom system document folder; it writes a temporary document, verifies its
  bytes, and renames it to a distinct final name. This custom path has passed
  compilation and filename tests but still needs a physical provider test.
  The desktop verifies the opened
  source path and descriptor before streaming a queued file.

Automated Qt tests cover protocol framing, identity, repository state,
incoming transfer resume, outgoing transfer offset and device isolation,
notification reconciliation, and daemon lifecycle. Android JVM tests cover
protocol fixtures, exact frame reads, and safe partial-download cleanup.
The staged desktop install passed an isolated D-Bus activation test and
`systemd-analyze verify` for its user unit. See `docs/feasibility/hardware.md`
for the physical test record.
An Ubuntu 26.04 Qt 6.10.2 build passes all seven desktop tests. CPack produces
a native DEB with the two binaries, D-Bus activation file, systemd user unit,
and desktop launcher; `apt-get -s install` resolves its declared runtime and
QML dependencies. The extracted package UI also loads offscreen with Ubuntu's
Qt 6.10 QML modules. Clean installation and upgrade testing are still pending.
The Settings page now exposes login startup through the systemd user manager;
the unit is absent on the development host, so enabling and disabling it still
need an installed-package test.

## Remaining Android MVP work, in dependency order

1. Validate the new authenticated DNS-SD rediscovery after Wi-Fi address
   changes; test phone reboot, laptop sleep/wake, network handoff, and OEM
   background restrictions. A debug test that edited the saved address was
   inconclusive because Android restarted the notification-listener process
   while preferences were being changed; the original pairing metadata was
   restored. Android 10–13 discovery now holds a short-lived Wi-Fi multicast
   lock as required on older platform releases. The paired-phone manual
   address fallback also verifies the existing TLS pin before saving a change.
   Reopening the Android app now restarts its foreground connection service
   when auto-connect is enabled, including after an app update stopped that
   service. The app-update receiver was tested on the Samsung phone: after
   `adb install -r`, Android ran the foreground service and the desktop showed
   the phone online without opening LinkDeck. This does not establish reboot
   or OEM process-kill reliability.
2. Exercise both transfer directions with large files, interruption, disk
   pressure, and two concurrent jobs on physical devices. Test the custom
   Android save folder on a provider that supports rename, plus grant loss.
3. Validate changed or revoked phone grants, large or unsupported image
   previews, cache expiry, and desktop preview rendering on physical hardware.
4. Validate the new DEB on a clean GNOME/KDE installation, upgrade
   migrations, tray behavior,
   accessibility, security fault tests, and the final dependency license
   inventory. A provisional desktop inventory is in `docs/dependency-inventory.md`.

Desktop cellular controls and an SMS composer now use PipeWire HFP and BlueZ
MAP respectively. The physical Samsung phone exposes both profiles: the
desktop has connected its HFP gateway and opened a MAP session, with the UI
showing both ready. No real call was placed and no SMS was sent during these
checks. Call audio and actual SMS delivery still require physical validation.
VoIP controls, SMS conversation history/RCS, automatic original-library import, iOS,
USB, and mirroring are later conditional phases. iOS work needs a Mac and
physical iPhone; its ordinary APIs do not provide Android-like cross-app
notification or call access.

The Android permission-based media catalog, Contacts and recent-call display,
and Share-sheet target now build and pass Android unit tests. A fresh APK was
installed on the Samsung phone through ADB. Android's photo and contact
permission prompts appeared, and the Share target accepted text and appeared
for text, images, PDFs, and multiple images. The desktop build, QML lint, and
all seven desktop test suites passed. The initial live sync was blocked because
the phone's saved desktop certificate pin differed from the current daemon's
certificate, so TLS correctly rejected the connection. The desktop now allows
an already trusted phone to use a fresh, explicitly approved invitation and
retains its existing device record. After that re-pair, ADB and desktop D-Bus
checks confirmed a live TLS connection and nonempty photo, contact, and recent
call collections without reading their contents. Selected-only photo grants,
permission revocation, and large libraries still need physical validation.

The desktop now has fixed-width Call/Message actions on recent-call and contact
rows, available on hover or keyboard focus. Photos has a persisted list/grid
switch. The November 12 revision below replaces the old preview pane. Native notification payloads now
include the title, escaped body, and a private cached app icon. Android resolves
launcher-app labels and renders bounded PNG icons; after installing the updated
APK through ADB, all 18 active forwarded notifications had icons on the desktop.
Desktop visual checks covered contact hover and scrolling, photo selection
across view changes, recipient-specific drafts, and the 1180×620 layout.

The desktop follows the November 11 reference with charcoal surfaces, cyan
accents, and a 52-pixel navigation bar beside a full-height translucent sidebar.
At 1280 pixels wide, the sidebar, list, and detail pane use approximately 28%,
41%, and 31% of the window. Recent calls use 64-pixel rows, date sections,
direction indicators, search, and hover/focus call and message controls. Every
recent call remains visible, including repeat calls from the same person.

The phone preview now uses the actual Android wallpaper after the user enables
wallpaper sync and grants the required Android access. Live or unavailable
wallpapers are reported explicitly. Notification cards retain
app icons, date labels, and individual dismiss buttons; clicking a card does not
navigate. Sidebar shortcuts control phone settings as described below. Calls show a Bluetooth connection state when unavailable and a contact's
call history when connected. The top Messages tab reuses the inline SMS composer
and its per-recipient drafts; it does not imply incoming conversation sync.

The Contacts tab within Calls includes an editable number field and keypad in the right pane. Calls
use a separate always-on-top window with caller photos, duration, answer/end,
PC mic mute, and PC/phone audio controls. Direct dialing connects the chosen
Bluetooth profile first; multi-number contacts use the inline dialer.

The current Qt 6.11.1 build passes QML lint and eleven CTest suites. New private-bus
tests cover call commands, nested gateway discovery, duplicate-send prevention,
SMS payload encoding, transfer failure/session loss, temporary-file cleanup,
and native notification details/icons. They do not contact real recipients or
open real audio devices. See [desktop communication](desktop-communication.md)
for setup and remaining limits.

### Phone controls and offline continuity

- The four phone shortcuts now control Do Not Disturb, sound/vibrate/silent,
  media access and Ring my phone. Calls contains Recents and Contacts sub-tabs.
- Android reports battery, actual sound/DND state, and optional media metadata
  through the authenticated foreground session every two seconds. Controls
  require a status received within 15 seconds; file-transfer sockets alone do
  not mark an updated phone as connected. Commands expire after 15 seconds,
  are delivered once, and report handset permission/errors inline.
- DND requires Android notification-policy access. On Android 15+, switching
  off LinkDeck's DND mode cannot disable another app's or system's DND rule.
  Media controls require notification-listener access and can be switched off
  independently of notification forwarding. No media metadata is forwarded
  while media controls are disabled. Ring uses the phone's alarm volume and
  stops after 30 seconds, on service shutdown, or using Stop ringing on either
  device; it does not change the user's sound profile or alarm volume.
- Phone state is stored in the existing device database. The desktop keeps a
  protected, bounded last-view snapshot of loaded contacts, call history,
  notification details and photo thumbnails. Losing the background service or
  restarting the UI preserves those views with offline controls disabled.
  Refreshes replace lists only after a successful response; removing a paired
  phone removes its cached items. The snapshot contains only previously loaded
  pages, not original photo files or a complete offline contacts database.
- Presence changes update existing device rows without rebuilding the phone
  header. The UI and tray share one service client/cache instance.

Validation on November 11: desktop build, QML lint, all 11 CTest suites, and
all 9 Android unit tests pass. The updated APK was installed via ADB on the
Samsung SM-M536B running Android 16. Live checks confirmed vibrate/normal,
DND on/off, media enable/disable, ring/stop, and automatic reconnection after
stopping/reopening the phone app. The phone's original sound, DND, and media
settings were restored at the end of the control test. Cached contacts, recent
calls and photo thumbnails remained available while offline. The final desktop
layout was checked at 1180×620 in light mode with software rendering and keyboard
navigation, alongside the dark reference layout.


### Desktop refinement — November 12

- Photos occupies the full content width. List/grid preference persists; grid
  captions appear on hover or keyboard focus. Clicking an item requests the
  original if needed and opens it in the default external media viewer. The
  old right-hand preview pane has been removed. Downloaded originals remain
  under Pictures/LinkDeck and can be reopened offline.
- Android now supplies bounded 320-pixel JPEG thumbnails. Media providers may
  return images larger than requested, so the sender explicitly scales them
  before upload. Progressive catalog updates appear every 25 items; a refresh
  preserves loaded pages instead of collapsing the gallery to its first page.
- The shell uses the opted-in phone wallpaper behind one shared blur pass and
  translucent panels, with a software/reduced-effects fallback. Frameless
  controls provide drag, edge resize, minimize, maximize/restore, and close.
  Home and the full Notifications page are removed; notifications remain in
  the sidebar, and paired devices are under Settings.
- Contacts always keeps its dialer, including without Bluetooth. The compact
  keypad fits the minimum window height. Notification dismiss controls appear
  on hover or keyboard focus. Available Android actions and explicit inline
  replies run through the authenticated, single-delivery command channel.
- A separate one-second phone status connection remains responsive during
  photo sync/import. Presence updates every two seconds and expires after
  15 seconds without a heartbeat. Refresh requests actual phone data and
  reports completion/error. Media/people observers coalesce changes; routine
  refreshes skip unchanged media catalogs. Both peers disable TCP delay for
  short request/response exchanges.

Validation: all 11 desktop suites, QML lint, Android assembly and all 9 JVM
checks pass. An isolated QML harness checked offline Contacts/Recents dialers,
full-width gallery, hover captions, dismiss hover/focus, list/grid, frameless
minimize/maximize/restore, Settings, and light/reduced-effects layout at
1180×620. ADB testing on the Samsung verified 320-pixel uploads and fresh
presence updates during a large library update, plus recovery after a connection interruption. A temporary local-only notification
app verified a normal PendingIntent action and a RemoteInput reply end to end;
it was disabled and uninstalled afterward. A generated 2400×1600 photo was
imported byte-for-byte and opened through the configured GNOME image viewer.
No real call, SMS, or user notification action was triggered by these checks.

The complete 2,894-item media snapshot finished successfully on the phone. A
subsequent manual refresh completed with no sync error and left the catalog
update timestamp unchanged, confirming unchanged photos were not uploaded again.
The final build is running; generated phone/desktop test media and the temporary
notification app were removed.

## Responsive layout and update stability (2026-11-13)

The minimum window size is now 640×520. Below 1120 pixels wide, a 76-pixel phone
rail keeps the wallpaper preview, battery, notification count, and sync shortcut
visible; phone details open in a drawer. The full sidebar is 336 pixels wide,
and the middle list receives 56% of the remaining width, with 44% for details.
Very narrow Calls/Messages views keep
the dialer or composer visible and expose contacts through a separate drawer.
Short windows scroll the phone controls with notifications. The compact dialer
keeps all twelve keys and call controls visible, and Settings remains scrollable.

Keyed snapshot models update contacts, recents, photos, and notifications in
place. Refreshes preserve loaded contact pages, selection, scrolling, keyboard
focus, and unsent drafts. Connection/status areas reserve their height; sound
choices and dialer suggestions use anchored menus. Contact selection no longer
slides the detail pane, and quick-action/window buttons retain their identities
as state changes.

Validation: all 13 desktop suites pass, including model-contract and paged
refresh regressions. The application QML test covers 49 cases: all six pages at
seven sizes from 640×520 to 1600×900, drawer transitions, keyboard selection of
suggestions, stable keypad/notification geometry, retained drafts and selection,
and light/reduced-motion rendering. The same checks pass at 150% scaling. QML
lint and whitespace checks pass. Tests use synthetic data and isolated buses;
no phone call, SMS, or real notification action is performed.
