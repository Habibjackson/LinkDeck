# Implementation status — 2026-10-25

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
  on the phone until separately imported. The desktop can now queue a selected
  original for the phone to send through the checked photo transfer path; this
  request path has passed loopback TLS tests and awaits physical validation.
  One physical picker selection reached
  the desktop catalog; the preview was not opened because the returned Android
  file name differed from the generated fixture. After the phone clear action,
  the desktop catalog had zero rows and the phone's saved selection list and
  pending-clear flag were empty; the paired phone remained online. The Android
  screen now separates browsing results from immediate imports and removes
  stale browsing messages when a new selection starts or access is cleared.
  Selection of the exact 79-byte fixture for desktop-requested import is still
  awaiting a live phone test. That fixture's hash is already in the import
  index, so a separate 139-byte PNG fixture was placed on the phone for the
  next requested-original test. The latest phone reply reported that this new
  image was available for browsing, but both the saved phone selection count
  and desktop catalog were still zero when checked, so no successful live
  requested-original result is claimed.
- The desktop can now request a selected image's original into a private,
  expiring preview cache without adding it to imports or transfer history.
  A TLS loopback test covers request binding, streaming, verification,
  temporary-file cleanup, and rejection of a mismatched asset. The updated
  Android client compiles and its JVM tests pass; physical preview validation
  is pending a catalog selection that is visible on both devices.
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
3. Validate desktop-requested original import, changed or revoked phone grants,
   and temporary original-preview behavior on a physical phone.
4. Validate the new DEB on a clean GNOME/KDE installation, upgrade
   migrations, tray behavior,
   accessibility, security fault tests, and the final dependency license
   inventory. A provisional desktop inventory is in `docs/dependency-inventory.md`.

Cellular controls remain behind a real HFP audio/control call test. No such
test has been possible yet. VoIP controls, full SMS, broad-library sync, iOS,
USB, and mirroring are later conditional phases. iOS work needs a Mac and
physical iPhone; its ordinary APIs do not provide Android-like cross-app
notification or call access.
