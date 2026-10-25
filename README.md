# LinkDeck

LinkDeck is an Android-first native Linux phone companion. This repository
currently contains a C++20/Qt 6 user daemon, a Qt Quick desktop shell, and a
Kotlin Android client. It implements QR invitation links, mutual TLS with pinned
device certificates, explicit desktop approval, trusted-device storage,
revocation, DNS-SD advertisement/discovery, foreground Android reconnection,
user-initiated text/link sharing in both directions, selected Android notification forwarding,
and approved Android-to-Linux file sending from the system document picker.
The Android photo picker can send user-selected images and videos into dated
desktop import folders. A separate document picker retains access to explicitly
selected phone media and shows bounded previews on the desktop; the user can
request an original from that catalog. The Photos page shows locally imported
media. A selected image can also be viewed on demand from a temporary,
size-limited original that expires without entering the import library; this
path passed a loopback test and a 139-byte physical phone transfer. The desktop
can also queue a selected file for a phone to download and
save in `Downloads/LinkDeck`. Android can instead use a user-selected folder
through the system document picker. This path verifies the saved bytes and
renames a temporary document before reporting success.
The desktop stores notification history with an adjustable retention period and
shows privacy-safe native alerts. The desktop also has a tested safe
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
Desktop-to-phone text waits in a per-device queue until the phone app fetches
it and the user taps Copy. Phone-to-desktop text arrives immediately.
The phone can discard incomplete private downloads without touching verified
files awaiting acknowledgement. Persistent mobile transfer jobs, notification actions,
messaging, and calls are not implemented. The UI hides unsupported controls.
Cellular call support
remains gated on a real HFP audio/control test; a connected phone without a
test call does not pass that gate. iOS requires a Mac and physical iPhone.

## Desktop build

The tested host is Ubuntu 26.04 with Qt 6.10.2 and 6.11.1, GCC 15, and CMake 4.2. The
minimum Qt version is 6.10. Required development dependencies are Qt Concurrent, Core,
DBus, Network, Qml, Quick, Sql, Test, and Widgets; OpenSSL; QtKeychain;
libqrencode; and the Qt SQLite plugin. Avahi is used for DNS-SD when available;
the manual address in the invitation works without it.

```sh
cmake -S . -B build -DCMAKE_PREFIX_PATH=/path/to/Qt/gcc_64
cmake --build build
ctest --test-dir build --output-on-failure
cmake --build build --target linkdeck_qmllint
```

Run `build/desktop/daemon/linkdeckd` in a graphical session, then
`build/desktop/app/linkdeck`. The UI speaks to the daemon over the user session
D-Bus. Closing the window does not stop the daemon. The desktop QR code opens
LinkDeck on Android; users can also paste the invitation text in the phone app.
An installed build adds a D-Bus activation entry for on-demand daemon startup
and a systemd user unit. Enable `linkdeckd.service` in the user session for
automatic startup at login, or use the Settings toggle after installing the
package. The toggle uses the [systemd user-manager API](https://www.freedesktop.org/software/systemd/man/latest/org.freedesktop.systemd1.html)
and changes the next login without stopping an active connection.
An Ubuntu 26.04 DEB can be built with
`cpack --config build/CPackConfig.cmake -G DEB`; it must be configured and built
against the distribution's Qt 6.10 development packages, not the local Qt 6.11
toolchain. The package has passed dependency resolution simulation, but clean
installation and upgrade tests remain release work.

## Android build

Install Android SDK platform 37 and build tools with a JDK 17, then run:

```sh
cd android
./gradlew :app:assembleDebug :app:testDebugUnitTest
```

The debug APK is for local testing. It requests internet and, on API 37+, local
network access. Notification forwarding is off until the user grants listener
access in Android settings, enables forwarding, and selects source apps in
LinkDeck. The system photo picker grants one-time import access, while the
document picker grants revocable access to selected items for desktop browsing;
no SMS, call-log, or broad storage permission is requested. A generated image completed
a physical-device import; the desktop protocol test also covers approval,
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
