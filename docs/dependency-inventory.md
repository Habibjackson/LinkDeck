# Dependency inventory (preview builds)

This records direct desktop runtime dependencies for the Ubuntu 26.04 preview
package. The license labels below come from the matching Ubuntu package
`copyright` files, not from a claim that every component in each source package
has one license. The Android APK dependency review and final notice bundle are
still release tasks.

| Component | Ubuntu 26.04 package/version checked | Package copyright summary | Delivery |
|---|---|---|---|
| LinkDeck | `linkdeck 0.1.0` | Apache-2.0 | Own source; `LICENSE` and `copyright` in the DEB |
| Qt 6 Core/Network/QML/Quick | `libqt6core6t64 6.10.2+dfsg-7`, `libqt6qml6` and `libqt6quick6 6.10.2+dfsg-3` | Source package lists LGPL-3 or GPL-2 for principal library files | Dynamically linked Ubuntu packages |
| QtKeychain | `libqt6keychain1 0.15.0-2` | BSD-2-Clause for principal files | Dynamically linked Ubuntu package |
| libqrencode | `libqrencode4 4.1.1-2build1` | LGPL-2.1+ for principal files | Dynamically linked Ubuntu package |
| OpenSSL | `libssl3t64 3.5.5-1ubuntu3.7` | Apache-2.0 for principal files | Dynamically linked Ubuntu package |

The DEB declares runtime package dependencies and does not copy these libraries
into its payload. A recipient can replace the shared libraries through the
distribution. [Qt's published LGPL obligations](https://www.qt.io/development/open-source-lgpl-obligations)
also call for a prominent Qt notice, LGPL text, corresponding library source
availability, and the ability to use a relinked library. Before a public
release, verify the actual installed package licenses and sources, include the
notices and LGPL text in the release materials, and check the Android APK's
transitive dependencies and Play distribution terms.
