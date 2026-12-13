#!/usr/bin/env bash
# Assemble the public assets locally. This script never pushes or publishes.
set -euo pipefail
umask 077
fail() { printf '%s\n' "$*" >&2; exit 1; }
[[ $# == 3 ]] || fail "Usage: $0 <tested.deb> <unsigned.apk> <new-output-directory>"
deb=$(realpath -e "$1")
apk=$(realpath -e "$2")
out=$(realpath -m "$3")
[[ ! -e "$out" && ! -L "$out" ]] || fail "Output already exists"
tools="${ANDROID_HOME:?Set ANDROID_HOME}/build-tools/37.0.0"
: "${LINKDECK_KEYSTORE:?Set the private keystore path}"
: "${LINKDECK_KEY_ALIAS:?Set the signing key alias}"
: "${LINKDECK_CERT_SHA256:?Set the expected release certificate SHA-256}"
expected=${LINKDECK_CERT_SHA256//:/}
[[ $expected =~ ^[0-9a-fA-F]{64}$ ]] || fail "Invalid certificate fingerprint"

version=$(dpkg-deb -f "$deb" Version)
[[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || fail "Unexpected release version"
[[ $(dpkg-deb -f "$deb" Package) == linkdeck && $(dpkg-deb -f "$deb" Architecture) == amd64 ]] ||
    fail "Expected a LinkDeck amd64 DEB"
depends=$(dpkg-deb -f "$deb" Depends)
[[ $depends == *'libqt6core6t64 (>= 6.10)'* ]] || fail "Build with Ubuntu 26.04 Qt 6.10"
badging=$("$tools/aapt2" dump badging "$apk")
[[ $badging == "package: name='org.linkdeck.app' "* && $badging == *"versionName='$version'"* ]] ||
    fail "Android package or version does not match the DEB"
[[ $badging != *application-debuggable* ]] || fail "Refusing a debuggable APK"
if "$tools/apksigner" verify "$apk" >/dev/null 2>&1; then
    fail "Expected an unsigned release APK"
fi
"$tools/zipalign" -c 4 "$apk"

mkdir -p "$(dirname "$out")"
work=$(mktemp -d "${out}.tmp.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
desktop="linkdeck_${version}_amd64.deb"
phone="LinkDeck-${version}-android.apk"
cp "$deb" "$work/$desktop"
"$tools/apksigner" sign --ks "$LINKDECK_KEYSTORE" --ks-key-alias "$LINKDECK_KEY_ALIAS" \
    --v4-signing-enabled false --out "$work/$phone" "$apk"
certs=$("$tools/apksigner" verify --print-certs "$work/$phone")
# Different signature schemes use different signer labels. Require a single
# certificate fingerprint across all signing schemes.
actual=$(awk '/certificate SHA-256 digest:/ {print $NF}' <<<"$certs" | sort -u)
[[ ${actual,,} == ${expected,,} ]] || fail "Unexpected signing certificate"
[[ $certs != *"CN=Android Debug"* ]] || fail "Refusing the Android debug key"
(
    cd "$work"
    sha256sum "$desktop" "$phone" > SHA256SUMS
    sha256sum -c SHA256SUMS
)
mv -T --no-clobber "$work" "$out"
[[ ! -d "$work" ]] || fail "Output directory changed during signing"
trap - EXIT
printf 'Verified release assets in %s\n' "$out"
