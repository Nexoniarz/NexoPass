#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Starts the program on a screen of its own and waits for its window.
set -euo pipefail
dir=$(mktemp -d)
trap 'kill "${app:-}" "${screen:-}" 2>/dev/null || true; rm -rf "$dir"' EXIT
Xvfb -displayfd 3 -screen 0 1280x900x24 -nolisten tcp 3>"$dir/display" 2>"$dir/xvfb.log" &
screen=$!
for _ in $(seq 100); do [ -s "$dir/display" ] && break; sleep 0.1; done
DISPLAY=:$(cat "$dir/display")
export DISPLAY HOME="$dir" NEXOPASS_HOME="$dir/data" NEXOPASS_CONFIG="$dir/config"
unset WAYLAND_DISPLAY
"$1" 2>"$dir/log" &
app=$!
for _ in $(seq 100); do
  kill -0 "$app" 2>/dev/null || { echo "The program ended early"; cat "$dir/log"; exit 1; }
  if xdotool search --onlyvisible --name '^NexoPass$' >/dev/null 2>&1; then
    sleep 2
    kill -0 "$app" || { cat "$dir/log"; exit 1; }
    echo "The window is open"
    exit 0
  fi
  sleep 0.1
done
echo "No window after 10 seconds"; cat "$dir/log"; exit 1
