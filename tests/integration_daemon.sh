#!/usr/bin/env bash
set -euo pipefail

daemon="$1"
temporary_data="$(mktemp -d)"
cleanup() {
    if [[ -n "${daemon_pid:-}" ]]; then
        kill "$daemon_pid" 2>/dev/null || true
        wait "$daemon_pid" 2>/dev/null || true
    fi
    rm -rf "$temporary_data"
}
trap cleanup EXIT

export XDG_DATA_HOME="$temporary_data"
export LINKDECK_LISTEN_PORT=0
"$daemon" &
daemon_pid=$!

for attempt in {1..50}; do
    if busctl --user call org.linkdeck.Service1 /org/linkdeck/Service1 \
        org.linkdeck.Service1 Version >/dev/null 2>&1; then
        break
    fi
    sleep 0.1
done

version="$(busctl --user call org.linkdeck.Service1 /org/linkdeck/Service1 \
    org.linkdeck.Service1 Version)"
[[ "$version" == 's "0.1.0"' ]]
busctl --user call org.linkdeck.Service1 /org/linkdeck/Service1 \
    org.linkdeck.Service1 Status >/dev/null
busctl --user call org.linkdeck.Service1 /org/linkdeck/Service1 \
    org.linkdeck.Service1 Quit >/dev/null
wait "$daemon_pid"
daemon_pid=""

[[ "$(find "$temporary_data" -name linkdeck.sqlite -type f | wc -l)" -eq 1 ]]
