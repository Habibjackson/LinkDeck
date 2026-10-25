# Hardware and toolchain inventory — 2026-10-25

- Host: Ubuntu 26.04.1 LTS on a ThinkPad T14 Gen 4.
- Qt 6.11.1, CMake 4.2.3, GCC 15.2.0, BlueZ 5.85, PipeWire 1.6.2, and
  WirePlumber 0.5.13 are present.
- `bluetoothctl list` reports one controller (`hci0`).
- `pw-cli info 0` confirms a running PipeWire user session.
- A Samsung SM-M536B running Android 16 (API 36) was connected over USB with
  authorized ADB and paired over Bluetooth. BlueZ reports it as bonded,
  trusted, and connected. The laptop's controller advertises both Handsfree
  and Handsfree Audio Gateway UUIDs.
- PipeWire detects the phone as a Bluetooth audio device. `EnumProfile` offers
  `audio-gateway`, and `Profile` reports it active; `wpctl status` exposed no
  Bluetooth sink or source during idle pairing. This is not evidence of call
  audio or call control.
- Java 17, Gradle 9.6, and the Android API 37 command line SDK were downloaded
  into `/tmp` for build validation because the system toolchain is absent.
  Xcode and an iPhone remain unavailable.

## Android local pairing gate

The installed debug APK and live desktop daemon completed protocol v1
enrollment on the physical SM-M536B over local Wi-Fi. The phone verified the
desktop certificate fingerprint from the short-lived invitation; the desktop
received an Android client certificate and required explicit approval before
adding the phone to its trusted registry. A fresh TLS connection using the
stored Android Keystore identity completed a `hello` exchange and showed
“Desktop authenticated and available” on the phone.

The first Android Keystore key permitted only SHA-256 signing and failed the
TLS 1.3 client handshake with `INCOMPATIBLE_DIGEST`. The corrected identity
permits `DIGEST_NONE` for TLS's prepared digest, as [Android's
KeyGenParameterSpec documentation](https://developer.android.com/reference/android/security/keystore/KeyGenParameterSpec.Builder)
recommends. The failed key alias was removed. DNS-SD registration succeeds,
and Android `NsdManager` found and resolved the `_linkdeck._tcp` service on the
same physical Wi-Fi network. The phone UI displayed the advertised IPv4
address and port. Blocked-multicast fallback still needs a separate test.
The desktop then revoked the test phone. Its next authenticated `hello` was
rejected, and a fresh QR invitation plus approval restored the pairing. A full
home filesystem temporarily prevented SQLite from committing revocation;
the same operation succeeded when space became available.

## Background connection prototype

On the physical Android 16 phone, the connected-device foreground service
kept the TLS session online after the app's Activity went to the home screen.
An authenticated `session.ping` updated the desktop last-seen timestamp. With
the daemon restarted on stable port 24801, the phone reconnected without
opening the Activity; a controlled restart took about 16 seconds from the
daemon's new start to the recorded `hello`. Boot startup, OEM process killing,
sleep/wake, and changed Wi-Fi addresses remain unverified. The first live
shutdown with an active socket exposed a daemon crash; socket cleanup was
fixed and a regression test added before the controlled restart passed.

## User-initiated sharing and notifications

After the user re-paired the phone, the installed Android app sent a harmless
text sample over a fresh authenticated TLS session. The desktop's
`SharedItems` API showed one item with the phone's device identity, and the
Android UI reported successful delivery. Replaying the same request ID is
covered by the local network test; no physical duplicate replay was run.

The user granted Android notification-listener access and opted in to Shell
notifications. A harmless `com.android.shell` test notification appeared in the
desktop `Notifications` API with source package, app label, title, available
body, and post time. The phone's active-snapshot path also sent another
user-selected app notification. Its private content is intentionally omitted
from this test record. Android callback latency, OEM process termination,
and cross-app redaction variation still need physical
tests. A further Shell alert snooze triggered an Android removal callback and
set the Linux record's `removedAt` field. The temporary Shell forwarding filter
was then disabled. Notifications are stored locally; desktop popups show only a
generic alert by default.

## Approved file transfer

The user selected a generated 37-byte Downloads file through Android's system
document picker. The daemon held the offer in `awaiting_approval` until that
exact transfer ID was approved. Android then sent the file over an additional
authenticated TLS socket, reported it saved, and the desktop inbox copy's
SHA-256 matched the source (`55a3aa545159b518f3650d3c67e49d694b84d8131f91b305504b422a1ee44e16`).
The C++ integration test covers approval, raw streaming, final verification,
and atomic publication. A 5 GiB physical transfer, interrupted resume, and two
simultaneous phone jobs remain unverified. Desktop-to-phone sending was tested
separately below.

## Desktop-to-phone text sharing

The desktop queued a harmless text sample for the paired Samsung device ID.
The updated Android client fetched it over a fresh pinned TLS session and
displayed a Copy action. The item remained in the desktop queue while merely
displayed, then disappeared after the phone's Copy action sent an authenticated
acknowledgement. A two-device repository test verifies that another device
cannot list or acknowledge the queued item. The phone currently fetches on an
explicit button tap, and an unacknowledged item remains in the local queue.

## Selected photo import

The user selected a generated 2×2 PNG using Android's system photo picker.
The picker exposed the asset as `1000163056.png`; its declared 79-byte content
hash matched the generated source. The desktop approved only that offer,
saved it in `Pictures/LinkDeck/2026/10`, and listed it through `Photos` as an
image. The saved file's SHA-256 matched the source
(`80a388137de01e2b87ad95ec600caab8b947bc953752717a445bef1efe2cbd2c`).
The protocol integration test separately verifies an invalid date is rejected
and a duplicate imported hash is declined. Browsing explicitly selected phone
media is implemented and covered by a loopback protocol test; broad library
browsing, large-batch import, and original metadata retention remain future work.

## Selected-media browsing and desktop-requested original

The earlier 79-byte PNG was already in the desktop import index, so it was not
used to validate a new requested import. A distinct 139-byte PNG named
`linkdeck-browse-original-test.png` was placed in the phone's Pictures folder.
After the user selected it with Android's browsing document picker, the phone
had one saved selection and the desktop catalog had one matching row with the
expected filename and size. The desktop queued that exact device and asset ID;
the phone service sent the original over authenticated TLS. The request reached
`completed`, and the saved file in `Pictures/LinkDeck/2026/10` matched the phone
source SHA-256:
`fc5bdb2b3bbf8220e8c8af9be0669076c37f362fa316aa1bab29aca1decde529`.

The desktop then requested a temporary original preview of the same selected
asset. The preview reached `completed` in a private `/tmp/linkdeckd-*` directory
with `0700` directory and `0600` file permissions. Its 139 bytes had the same
SHA-256. The permanent photo count remained two before and after the preview;
no preview transfer-history row was added. Large images, preview cache expiry,
actual Qt window rendering, and permission loss during transfer still need
physical tests. The loopback test separately covers mismatched asset rejection
and cleanup on catalog clear.

## App-update reconnection

With auto-connect enabled, the updated Android client received
`ACTION_MY_PACKAGE_REPLACED` after `adb install -r` on the Samsung phone.
The `DesktopConnectionService` was running as a foreground `connectedDevice`
service, and the Linux daemon reported the phone online without the app being
opened. Android documents this broadcast as an exception to background
foreground-service start restrictions: [Android foreground-service launch
restrictions](https://developer.android.com/develop/background-work/services/fgs/restrictions-bg-start).
This single result does not prove reboot, network-handoff, or OEM-kill recovery.

## Desktop-to-phone file transfer

The desktop queued a generated 40-byte text file for the paired Samsung
device. The updated Android client fetched its device-scoped offer, downloaded
the bytes into app-private storage, verified SHA-256, and published a copy to
`Download/LinkDeck` through a pending MediaStore entry after a second hash
check. The phone acknowledged the queue item only after saving. The desktop
queue then emptied. ADB verified the saved file SHA-256 matched the source
(`708e64458e8db4f5c88d5afa1789c91ee76ade0ae071025720d559550d996d4d`).
The C++ network test covers a resume offset and rejection of another paired
device's list/ack requests. A 5 GiB physical transfer, interrupted physical
resume, two concurrent phone downloads, and changed-source behavior remain
unverified. The phone currently needs storage for a private copy and a
published copy.

## HFP gate

The paired-phone preflight above is complete. No real cellular call, HFP
command, or bidirectional Bluetooth call-audio test was performed because a
test call was unavailable. Simulated events can test UI state but cannot pass
the HFP gate. Record incoming/outgoing call control, microphone and speaker
direction, mute/hangup, and disconnect recovery on GNOME and KDE before deciding
whether to implement a production `ICallBackend`.
