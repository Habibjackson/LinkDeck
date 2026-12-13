<img src="desktop/app/qml/assets/linkdeck.svg" width="80" alt="LinkDeck icon">

# LinkDeck

[Preview installation and limitations](docs/releases/v0.1.0-notes.md) · [Release checklist](docs/releases/v0.1.0-plan.md)

LinkDeck is an Android-first native Linux phone companion. This repository
currently contains a C++20/Qt 6 user daemon, a Qt Quick desktop shell, and a
Kotlin Android client. It implements QR invitation links, mutual TLS with pinned
device certificates, explicit desktop approval, trusted-device storage,
revocation, DNS-SD advertisement/discovery, foreground Android reconnection,
user-initiated text/link sharing in both directions, selected Android notification forwarding,
and approved Android-to-Linux file sending through Android's Share sheet.
The phone asks Android for photo access; the user can grant all photos or a
selected set on supported Android versions. The PC Photos page displays
thumbnails for the allowed library. Click a photo for a fullscreen preview.
**Open original** downloads the file if needed and opens it in the default
viewer. Previously downloaded originals open offline. The phone can also share contacts and, with a separate
permission, recent call history alongside the PC dialer. The desktop
can also queue a selected file for a phone to download and
save in `Downloads/LinkDeck`. Android can instead use a user-selected folder
through the system document picker. This path verifies the saved bytes and
renames a temporary document before reporting success.
The desktop stores notification history with an adjustable retention period and
shows native alerts with the source app icon, title, and notification details.
The desktop also has a tested safe
incoming-file receiver with resumable partial files and atomic publication.
The Linux Settings screen can choose or reset the incoming-file folder.
Queued desktop files are opened without following a final symlink and checked
against the selected canonical path before bytes are sent.

The application is **in development**. Background reconnect works on the
tested phone and LAN. Android now retries DNS-SD discovery when a saved
address fails, while retaining the certificate pin; changed-network and boot
behavior need physical tests. A package update did restart the phone's
foreground service and reconnect it on the tested Samsung. A paired phone can
also verify and save a manual
desktop address when multicast discovery is blocked.
Open **Transfers → Text and links** (the copy icon in narrow windows) to send
text or HTTP(S) links up to 16 KiB to a paired phone, copy received items,
or clear received history or pending shares across all phones. On Android,
open **Transfers → Receive → Check for text and links**.
Desktop-to-phone text waits in a per-device queue until the phone app fetches
it and the user taps Copy. Phone-to-desktop text arrives immediately.

For a one-time paste, open **Text and links → Clipboard** in LinkDeck
(**Ctrl+Shift+V**) and choose **Paste into draft**. Review the draft before
sending with **Ctrl+Enter**. Android has the same paste option in **Transfers → Send**.

For live sharing, select a paired phone, click **Sync for 5 min**, then choose
**Start clipboard sync** on Android under **Transfers → Send**. Keep that
screen focused. Android restricts background clipboard access, so use the
draft's text selection to copy while syncing. Only new plain text up to
16 KiB is shared. Rapid copies can replace an earlier pending copy.
Avoid passwords and codes since apps may omit sensitivity flags.
The desktop keeps the ten most recent distinct copies in memory. Stop sync,
close the panel or leave the Android screen to end the session and clear
LinkDeck's live history. This leaves system clipboards and any external
clipboard history intact.

The phone can discard incomplete private downloads without touching verified
files awaiting acknowledgement. Hover or keyboard-focus a recent-call or contact
row to dial directly or compose an SMS in the main pane. A floating, always-on-top
call window shows caller details, contact photos, mute, and audio switching. Calls use PipeWire's Bluetooth
telephony service; SMS composition uses BlueZ's Message Access Profile. Select
the paired Bluetooth phone in the inline connection selector, connect the relevant profile, and
allow message access on Android if asked. No call or SMS is sent until its
explicit action is pressed. PC call audio requires `pipewire-bin` and suitable
microphone/speaker defaults; SMS requires `bluez-obexd`. SMS history, RCS,
and automatic phone-to-PC retries are not implemented. App notification cards
expose supported phone actions and inline replies; sending a reply requires an
explicit Send click. Only enabled notification sources expose actions.
Real cellular call audio and SMS delivery still require physical validation;
connection detection alone does not pass that gate. iOS requires a Mac and
physical iPhone. See [desktop communication](docs/desktop-communication.md)
for setup, behavior, and the hardware verification record.

## Install on Ubuntu 26.04

Use a DEB built with Ubuntu’s Qt packages. From the folder containing the
downloaded package, install it with APT so dependencies are resolved.

```sh
sudo apt install ./linkdeck_0.1.0_amd64.deb
systemctl --user daemon-reload
```

Launch **LinkDeck** from Applications in your normal desktop session. The
background service starts on demand. Unlock your login keyring if prompted.
Install the companion APK on Android 10 or later and join the same Wi-Fi.
Bluetooth is optional for pairing. Set it up separately for calls and SMS.
Use **Settings → Start at login** if you want the background service at sign-in.

## Desktop build

The tested host is Ubuntu 26.04 with Qt 6.10.2 and 6.11.1, GCC 15, and CMake 4.2. The
minimum Qt version is 6.10. Required development dependencies are Qt Concurrent, Core,
DBus, Network, Qml, Quick, Sql, Test, and Widgets; OpenSSL; QtKeychain;
libqrencode; and the Qt SQLite plugin. Avahi is used for DNS-SD when available;
the manual address in the invitation works without it.
On Ubuntu 26.04, install the QtKeychain and QR code development packages with
`sudo apt install qtkeychain-qt6-dev libqrencode-dev`.
The desktop uses Qt's SVG image plugin, Qt Quick Effects, and Qt Core QML
settings (`qt6-svg-plugins`, `qml6-module-qtquick-effects`,
`qml6-module-qtcore`, `qml6-module-qtquick-controls`, and
`qml6-module-qtquick-dialogs` on Ubuntu); the DEB declares these runtime dependencies.

```sh
cmake -S . -B build -DCMAKE_PREFIX_PATH=/path/to/Qt/gcc_64
cmake --build build
ctest --test-dir build --output-on-failure
cmake --build build --target linkdeck_qmllint
```

The build enables strict compiler warnings by default
(`-DLINKDECK_WARNINGS=OFF` disables them). Add `-DLINKDECK_WERROR=ON` to fail on
any warning, or `-DLINKDECK_SANITIZE=ON` for an AddressSanitizer and
UndefinedBehaviorSanitizer build.

Run `build/desktop/daemon/linkdeckd` in a graphical session, then
`build/desktop/app/linkdeck`. The UI speaks to the daemon over the user session
D-Bus. Closing the window does not stop the daemon.

On first launch, check the setup steps and choose **Show QR code** on the PC.
If the PC is not ready, **Check connection** explains how to fix the issue.
On Android, open LinkDeck and tap **Scan QR code** or **Enter pairing code**.
Keep both devices on the same local network, confirm the phone’s name and
click **Approve** on the PC. The QR and manual codes expire together after
two minutes. **New code** replaces both codes and **Back** invalidates
the current invitation. Only the Android companion ships in this release.

After pairing, LinkDeck opens **Home**. Use **Send file** or **Text and links**
to queue something for your phone, even when it is offline. With a single
connected phone that supports remote controls, **Ring phone** helps you find it.
Home shows recent photos, transfers and calls. Transfers awaiting approval
appear first. Selecting a call opens its details without placing a call.
To manage notifications, choose **Manage** in the phone sidebar, press
**Ctrl+Shift+N**, or open **Settings → Manage notifications**. Search the
100 most recent visible notifications by app, title or message. Choose an
app from **All apps** to narrow the results or mute its desktop pop-ups
across paired phones. Muted apps stay in the menu so you can unmute them
even with no recent messages. Their notifications still appear in LinkDeck.

**Dismiss results** removes the confirmed matches from the desktop list.
If a result changes before confirmation, review the refreshed list and try
again. **Settings → Clear history** deletes all saved notification history
on this PC, including older items. Neither action dismisses alerts on the phone.

If a phone is offline, select **Troubleshoot** on Home. You can also open
**Settings → Connection check** at any time or use **Troubleshoot connection**
when pairing fails. The check shows whether the desktop service is responding,
which port it is listening on, and when each offline phone last connected.
The available action depends on what needs attention.

- **Start service** starts the installed LinkDeck user service for this session
  without changing your start-at-login preference. This option appears when
  the PC can find the systemd user unit.
- **Retry now** checks the desktop keyring and opens the network port again
  after you fix the problem. LinkDeck also retries automatically. Your paired
  devices and their saved identity stay in place.
- For an offline phone, open **Settings → Connection** in LinkDeck on Android.
  Tap **Check connection** and optionally turn on **Keep connected** for
  automatic reconnection. Select **Check again** on the PC to refresh its
  view of the phone.

Calls and messages use a separate Bluetooth connection.

On desktops with a system tray, closing the window keeps LinkDeck in the tray.
Choose **Open LinkDeck** or launch the app again to restore the same window.
The tray shows the LinkDeck logo when connected. A slash badge means the
phone is offline. An amber exclamation mark means a transfer needs approval.
Choose **Review transfers** to inspect the request before accepting or declining it.
The tray menu also lets you send files, share text and links, sync a phone,
or start and stop ringing. With multiple phones, check the name beside each
sync or ring action.

Press **Ctrl+K** or select the magnifying glass in the top bar to search
LinkDeck on this PC. Type a name, number, message snippet, file name or photo
date. Use the category buttons to narrow results, ↑ and ↓ to select a match,
Enter to open it, and Escape to close. Closing search clears the query.
Choose the message icon beside a contact to open the SMS composer.
Opening a result never sends a message or starts a call.

Search covers contacts in the local desktop service (cached contacts when
offline), unsent drafts for the current messaging connection, visible
notifications, loaded photos, queued files and recent transfers. Message text
comes from drafts and notifications. LinkDeck does not fetch SMS history.
Use **Load more** in Photos to make older photos searchable.

Press **Ctrl+0** for Home. Ctrl+1 through Ctrl+5 open Calls, Photos, Contacts,
Transfers and Messages respectively. The folder button opens Transfers and
the gear opens Settings and paired devices.

Photos groups the library by capture date and remembers your grid or list
preference. Choose **Select**, pick up to 20 items per phone, then choose
**Download**. Originals are saved under `Pictures/LinkDeck` by capture date.
Items the phone queue cannot accept stay selected for retry. Use **Load more**
to browse older items without losing your selection.

Use the arrow keys to navigate, Space to toggle selection and Enter to preview.
In fullscreen, Left and Right switch photos and Escape returns to the gallery.
**Full quality** requests a temporary preview for supported images up to
64 MiB. Browsing thumbnails does not request an original.

Contact and recent-call rows reserve space for hover actions so labels do not move.
The desktop adapts down to 640×520: the phone sidebar becomes a slim rail on
narrow windows, keeping its wallpaper preview, battery, notifications, and sync
shortcut visible. Clicking the phone opens the full controls. The full sidebar
is 336 pixels wide; the middle list gets 56% of the remaining space and the
right-hand panel gets 44%. Compact Calls/Messages views open the contact list through
“Browse contacts.” Short windows let the phone controls and notifications
scroll together. Updates retain list positions, the selected contact, and
unsent message drafts; refreshing contacts preserves every page already loaded.
The desktop uses charcoal surfaces, cyan accents, compact call rows, and a
translucent phone/notification sidebar. Its frameless window supports dragging,
edge resizing, minimize, maximize/restore, and close. When wallpaper sync is
enabled on Android, the actual phone wallpaper becomes the blurred background. Home, Calls, Messages and Photos sit in the
top navigation. Calls combines Recents and Contacts. File transfers remain in
the folder button. The four phone shortcuts control Do Not Disturb, the sound
profile, media access, and Ring my phone. The last loaded phone information
remains visible offline, with the last connection time and live controls disabled.
Contacts keeps its dialer visible without Bluetooth. Refresh requests a real
phone sync; separate status heartbeats keep large photo updates from making
the phone appear offline. Library changes refresh automatically, and unchanged
photo libraries skip repeat thumbnail uploads.
Settings remembers the light/dark palette, translucent panels, depth and blur,
and reduced-motion preference. Menus use a frosted in-app backdrop on supported
graphics backends; software rendering keeps the color treatment without GPU
blur or shadows. Reduced motion removes animated transitions.
If the development Qt build aborts on a GNOME `xsettings` schema error, launch
the UI with `QT_QPA_PLATFORMTHEME=generic QT_QPA_PLATFORM=xcb build/desktop/app/linkdeck`.
An installed build adds a D-Bus activation entry for on-demand daemon startup
and a systemd user unit. Enable `linkdeckd.service` in the user session for
automatic startup at login, or use the Settings toggle after installing the
package. The toggle uses the [systemd user-manager API](https://www.freedesktop.org/software/systemd/man/latest/org.freedesktop.systemd1.html)
and changes the next login without stopping an active connection.
An Ubuntu 26.04 DEB can be built with
`cpack --config build/CPackConfig.cmake -G DEB`; it must be configured and built
against the distribution's Qt 6.10 development packages, not the local Qt 6.11
toolchain. The Linux CI job builds and installs the DEB in its Ubuntu
container. `packaging/deb/verify-install.sh` checks the installed launcher,
service paths and D-Bus activation in an isolated desktop session. Upgrades
and keyring prompts still need testing on a graphical desktop.

## Android Home

Home shows the paired PC’s address and the current background connection.
**On demand** means that Keep connected is off. **Reconnect now** is
available when the service has stopped or is waiting to retry. If the PC
identity changes, verify the PC before pairing again.

Choose **Send files** to pick up to 20 files or photos in Android. Review the
selection and tap Send before approving on the PC. **Send text or a link**
opens your draft. **Receive from PC** opens the incoming files and links tab.

## Receiving files on Android

On the PC, drop local files onto the LinkDeck window or use **Transfers →
Choose files**. Review the filenames, sizes and destination phone. Add or
remove files before choosing **Send files**. If the phone is offline, use
**Queue files**. Each phone can have up to 20 files waiting at once.

LinkDeck checks the files one at a time. **Stop** leaves already queued
files in Transfers. If a file changes or cannot be read, remove it and
select it again. Keep the originals in place until Transfers shows **Saved
on phone**. You can cancel a queued file from Transfers.

On Android, open **Transfers → Receive**. With **Keep connected** on, choose
**Enable file alerts** if prompted and allow notifications. LinkDeck checks
for queued files about every 10 seconds on the existing connection. A single
notification shows the count and total size. Dismissing it silences those
files until a new one arrives.

Tap the notification to review the files and choose **Save file** for each
one you want. Opening Receive also checks the queue automatically. **Refresh**
works even with alerts off. Use **Download settings** to change the save
folder or manage file alerts. File alerts do not require notification
forwarding or access to other apps’ notifications.

### Resuming a download

After you choose **Save file**, LinkDeck remembers that download. With **Keep
connected** on, an interrupted download resumes when the PC reconnects, even
if file alerts are off. After a force stop, reopen LinkDeck. With background
connection off, open **Transfers → Receive** to resume.

**Pause** keeps the partial file until you choose **Resume download**.
Changing the save folder pauses automatic recovery. If Android stopped while
publishing a file, check the destination and choose **Already saved** or
**Retry save**. An interrupted confirmation retries without saving a new copy.

### Desktop transfer center

Open **Transfers** to review approvals, monitor active transfers and search
recent history by file name, phone or status. **Active** includes files waiting
on the phone. **History** shows finished, declined, failed and interrupted
items from the 50 most recent records. Progress uses bytes received or sent
by this PC. Speed and time remaining appear after two samples and disappear
when progress stalls. Android confirms the final save separately.

Choose **Cancel** to remove a queued or active send. **Retry** opens the
file review with the original phone selected. LinkDeck remembers up to 50
recent source selections in memory. After restarting, choose the file again.
Review the destination and confirm before sending. **Stop** interrupts an
incoming file and retains its partial download for a retry from Android.
Photo imports use their own controls. **Clear history** affects all finished
records, including ones hidden by the search. It keeps active transfers and saved files.

### Resuming a send from Android

Use **Retry transfer** while the original transfer is open. After an app
restart, share the same file again with **Send to PC** and approve it on
the same PC. LinkDeck checks the file before resuming from the bytes the PC
already received. Re-sharing renews the source app’s temporary file access.
LinkDeck keeps up to 64 interrupted send records without copying the file.

## Android build

Install Android SDK platform 37 and build tools with a JDK 17, then run:

```sh
cd android
./gradlew :app:assembleDebug :app:testDebugUnitTest
```

The debug APK is for local testing. It requests internet and, on API 37+, local
network access. Notification forwarding is off until the user grants listener
access in Android settings, enables forwarding, and selects source apps in
LinkDeck.

In **Settings → Phone data**, choose separately whether to share photos and
videos, contacts or recent calls. All three are optional. Android asks for
access when you tap **Allow**. On Android 14 and later you can select specific
photos and videos. If you decline, retry from that card or choose **Open
Android settings → Permissions**. If sharing is off, return to LinkDeck and
tap **Share** to start it. If sharing is paused, restoring access resumes it.
**Turn off** stops sharing without changing Android permissions.

`READ_CALL_LOG` is
restricted by [Google Play policy](https://support.google.com/googleplay/android-developer/answer/10208820),
so a store release needs an approved declaration or a different product design.
The policy lists cross-device call synchronization as a possible exception,
subject to review; this display-only history is not guaranteed to qualify.
The new permission sync and Share target still need
physical-device validation. A generated image completed the earlier
picker-based physical import; the desktop protocol test also covers approval,
cataloging, and duplicate rejection.
For custom phone save folders, [Android's Storage Access Framework](https://developer.android.com/training/data-storage/shared/documents-files)
requires the user's folder selection; Android 11+ does not allow selecting the
Downloads root. The custom-folder path awaits a physical provider test.

## Design and validation

`protocol/v1.md` defines the control envelope. `docs/adr/` records the
architecture and `docs/feasibility/hardware.md` records physical-device tests.
`docs/implementation-status.md` lists the remaining MVP gates.
The physical Samsung SM-M536B completed mutual TLS enrollment and a fresh
authenticated connection, text sharing, and a selected test notification on
2026-10-25. An approved 37-byte Android-to-Linux file matched the source
SHA-256. A generated PNG was also imported without byte changes. It did not
perform a cellular call. A generated 40-byte desktop file was saved to the
phone's Downloads/LinkDeck folder with the same SHA-256 as its source.

LinkDeck's own source is Apache-2.0. Qt, QtKeychain, and libqrencode are
dynamically linked; packaging must preserve their license notices and meet
their applicable LGPL/BSD requirements.
