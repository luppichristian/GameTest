#!/bin/sh
# A live Escape would end Snake before it can reach the recorded score.
set -eu
unset WAYLAND_DISPLAY WAYLAND_SOCKET
export XDG_SESSION_TYPE=x11
"$1" --test-mode=replay --test="$2" &
pid=$!
trap 'kill "$pid" 2>/dev/null || true' EXIT
timeout 10 xdotool search --sync --onlyvisible --name '^Snake$' windowfocus
sleep 0.3
xdotool key Escape
wait "$pid"
trap - EXIT
