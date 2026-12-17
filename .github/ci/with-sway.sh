#!/usr/bin/env bash
# Runs a command with a headless sway compositor, so the Wayland tests have a display.
set -euo pipefail

if [[ -z ${XDG_RUNTIME_DIR:-} ]]; then
    XDG_RUNTIME_DIR=$(mktemp -d)
    export XDG_RUNTIME_DIR
fi
chmod 700 "$XDG_RUNTIME_DIR"

log="$XDG_RUNTIME_DIR/sway.log"
WLR_BACKENDS=headless WLR_RENDERER=pixman WLR_LIBINPUT_NO_DEVICES=1 \
    sway --unsupported-gpu --config /dev/null >"$log" 2>&1 &
sway_pid=$!
trap 'kill "$sway_pid" 2>/dev/null || true' EXIT

for _ in $(seq 100); do
    socket=$(find "$XDG_RUNTIME_DIR" -maxdepth 1 -name 'wayland-*' ! -name '*.lock' -printf '%f\n' -quit)
    if [[ -n $socket ]]; then
        break
    fi
    if ! kill -0 "$sway_pid" 2>/dev/null; then
        cat "$log" >&2
        echo "sway exited before it opened a Wayland socket" >&2
        exit 1
    fi
    sleep 0.1
done

if [[ -z $socket ]]; then
    cat "$log" >&2
    echo "sway didn't open a Wayland socket" >&2
    exit 1
fi

export WAYLAND_DISPLAY=$socket
"$@"
