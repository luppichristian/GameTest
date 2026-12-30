#!/bin/sh
# Use a private compositor with no X11 fallback or access to the desktop.
set -eu
unset WAYLAND_SOCKET
XDG_RUNTIME_DIR=$(mktemp -d)
export XDG_RUNTIME_DIR WAYLAND_DISPLAY=gametest XDG_SESSION_TYPE=wayland
weston --backend=x11-backend.so --use-pixman --socket="$WAYLAND_DISPLAY" --no-config --idle-time=0 >"$XDG_RUNTIME_DIR/log" 2>&1 &
pid=$!
cleanup() {
  kill "$pid" 2>/dev/null || true
  wait "$pid" || true
  rm -rf "$XDG_RUNTIME_DIR"
}
trap cleanup EXIT
i=0
while [ ! -S "$XDG_RUNTIME_DIR/$WAYLAND_DISPLAY" ]; do
  i=$((i + 1))
  if [ "$i" -gt 100 ] || ! kill -0 "$pid" 2>/dev/null; then
    cat "$XDG_RUNTIME_DIR/log"
    exit 1
  fi
  sleep 0.05
done
unset DISPLAY
"$1" --test-mode=record --test="$XDG_RUNTIME_DIR/wayland.gmt"
"$1" --test-mode=replay --test="$XDG_RUNTIME_DIR/wayland.gmt"
"$1" --test-mode=replay --test="$2"
