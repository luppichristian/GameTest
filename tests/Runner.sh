#!/bin/sh
set -eu
export GMT_TEST_XVFB=1 WAYLAND_DISPLAY=outside XDG_SESSION_TYPE=wayland
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
cd "$dir"
"$1" record "$2" "folder/first run" --isolated -- "two words"
cp "tests/folder/first run.gmt" tests/second.gmt
ln -s .. tests/folder/loop
"$1" replay "$2" --jobs 2 --isolated -- "two words"
if "$1" replay /bin/false second; then exit 1; fi
