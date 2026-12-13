#!/bin/bash
# Run against an extracted DEB, then smoke-test a temporary prefix or a clean CI install.
set -euo pipefail
package=$(realpath "${1:?Provide a LinkDeck DEB}")
prefix=$(realpath "${2:-/usr}")
temporary=$(mktemp -d)
trap 'rm -rf -- "$temporary"' EXIT
dpkg-deb -x "$package" "$temporary/deb"
root="$temporary/deb/usr"
test -x "$root/bin/linkdeck"
test -x "$root/bin/linkdeckd"
grep -Fxq 'ExecStart=/usr/bin/linkdeckd' "$root/lib/systemd/user/linkdeckd.service"
grep -Fxq 'Exec=/usr/bin/linkdeckd' "$root/share/dbus-1/services/org.linkdeck.Service1.service"
desktop-file-validate "$root/share/applications/linkdeck.desktop"
grep -Fxq 'Icon=linkdeck' "$root/share/applications/linkdeck.desktop"
test -s "$root/share/icons/hicolor/scalable/apps/linkdeck.svg"
test -s "$prefix/share/icons/hicolor/scalable/apps/linkdeck.svg"
grep -Fxq "Exec=$prefix/bin/linkdeckd" "$prefix/share/dbus-1/services/org.linkdeck.Service1.service"
grep -Fxq "ExecStart=$prefix/bin/linkdeckd" "$prefix/lib/systemd/user/linkdeckd.service"

export HOME="$temporary" XDG_RUNTIME_DIR="$temporary" XDG_DATA_DIRS="$prefix/share"
export XDG_DATA_HOME="$temporary/data" XDG_CONFIG_HOME="$temporary/config" XDG_CACHE_HOME="$temporary/cache"
export QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software QT_QPA_PLATFORMTHEME=generic
unset DBUS_SESSION_BUS_ADDRESS DISPLAY WAYLAND_DISPLAY
export DBUS_SYSTEM_BUS_ADDRESS="unix:path=$temporary/no-system-bus"
# Permit activation of LinkDeck only. No host portals, keyring prompts or Bluetooth.
mkdir "$temporary/services"
cp "$prefix/share/dbus-1/services/org.linkdeck.Service1.service" "$temporary/services/"
cat > "$temporary/session.conf" <<EOF
<busconfig>
  <type>session</type>
  <listen>unix:tmpdir=$temporary</listen>
  <auth>EXTERNAL</auth>
  <servicedir>$temporary/services</servicedir>
  <policy context="default">
    <allow send_destination="*"/>
    <allow receive_sender="*"/>
    <allow own="*"/>
  </policy>
</busconfig>
EOF
dbus-run-session --config-file="$temporary/session.conf" -- bash -eu -c '
    # No real keyring or phone is required to exercise service activation.
    "$1/bin/linkdeck" &
    ui=$!
    trap "kill $ui 2>/dev/null || true" EXIT
    for attempt in {1..100}; do
        kill -0 "$ui"
        if busctl --user --timeout=2 call org.freedesktop.DBus /org/freedesktop/DBus org.freedesktop.DBus NameHasOwner s org.linkdeck.Service1 | grep -q "b true" &&
           busctl --user --timeout=2 introspect org.linkdeck.Desktop1 /org/linkdeck/Desktop1 org.linkdeck.Desktop1 >/dev/null 2>&1; then
            echo "LinkDeck launcher and service activation passed"
            exit 0
        fi
        sleep 0.1
    done
    echo "Desktop window did not initialize" >&2
    exit 1
' verify "$prefix"
