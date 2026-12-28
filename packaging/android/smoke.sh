#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Nexoniarz
#
# Installs an app on the emulator or phone that adb finds, opens it and looks
# whether its window is there and stays:
#
#   packaging/android/smoke.sh NexoPass.apk [SCREENSHOT.png]
set -euo pipefail

readonly APP=com.nexoniarz.nexopass
readonly STAYS=10  # seconds; the fonts and the key store are loaded by then
apk=${1:?the .apk}
adb=${ADB:-${ANDROID_HOME:-$HOME/Android/Sdk}/platform-tools/adb}

"$adb" install -r "$apk"
"$adb" logcat -c
"$adb" shell am start -W -n "$APP/.android.MainActivity"
sleep "$STAYS"
if [ -n "${2:-}" ]; then "$adb" exec-out screencap -p >"$2"; fi
if ! "$adb" shell pidof "$APP" || ! "$adb" shell dumpsys activity activities | grep -E 'ResumedActivity.*'"$APP" >/dev/null; then
  echo "The app isn't running anymore" >&2
  "$adb" logcat -d -t 200 >&2
  exit 1
fi
echo "The window is open"
