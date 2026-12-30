#!/bin/sh
# The runner must isolate the game from input on the caller's display.
# CTest gives this script its own Xvfb server, separate from the desktop.
set -eu
"$1" replay "$2" "$3" --isolated &
pid=$!
trap 'kill "$pid" 2>/dev/null || true' EXIT
sleep 1
if xdotool search --onlyvisible --name '^Snake$' >/dev/null; then
  echo "Snake appeared on the caller's display" >&2
  exit 1
fi
xdotool key Escape
wait "$pid"
trap - EXIT
