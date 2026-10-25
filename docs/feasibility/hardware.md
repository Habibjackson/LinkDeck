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
from this test record. Android callback latency, notification removal on phone,
OEM process termination, and cross-app redaction variation still need physical
tests. Notifications are stored locally; desktop popups show only a generic
alert by default.

## HFP gate

The paired-phone preflight above is complete. No real cellular call, HFP
command, or bidirectional Bluetooth call-audio test was performed because a
test call was unavailable. Simulated events can test UI state but cannot pass
the HFP gate. Record incoming/outgoing call control, microphone and speaker
direction, mute/hangup, and disconnect recovery on GNOME and KDE before deciding
whether to implement a production `ICallBackend`.
