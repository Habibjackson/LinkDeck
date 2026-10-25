# ADR 0001: Native service and local transport

Status: Accepted for the Android-first implementation.

The Linux background process is a C++20 Qt user service. A separate Qt Quick
process presents state through a versioned session D-Bus interface. Phone
clients will connect over authenticated TLS on the local network. DNS-SD is a
locator only; it cannot enroll or authorize a device. Bluetooth HFP is a
separate call-audio path and cannot substitute for data-channel pairing.

Control messages use bounded length-framed JSON over Qt Network TLS. This
keeps the first implementation within the required Qt stack. WebSocket and
HTTPS remain alternatives if a concrete interoperability need appears.
Credentials belong in the desktop Secret Service, Android Keystore, and iOS
Keychain. The daemon must not enable a network listener until an identity and
trust store are working.

The first release is a native Ubuntu 26.04 DEB and Android 10+ client. The
project source uses Apache-2.0. iOS implementation requires a Mac and physical
iPhone, which are not currently available to this workspace.
