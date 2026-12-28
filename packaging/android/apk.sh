#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Nexoniarz
#
# Makes the Android app of finished libraries:
#
#   packaging/android/apk.sh OUT.apk DEPS arm64-v8a=build/libnexopass.so [x86_64=...]
#
# DEPS is a folder made by packaging/deps.sh android-...: NTK's Java and fonts
# are in it. Needs the Android SDK and a JDK. Signs with NEXOPASS_KEYSTORE,
# NEXOPASS_KEYSTORE_PASSWORD, NEXOPASS_KEY_ALIAS and NEXOPASS_KEY_PASSWORD, or
# with Android Studio's debug key. NEXOPASS_DEBUG=1 makes a debuggable app.
set -euo pipefail

readonly TARGET=36  # the Android version whose rules the app follows; raising it needs a look at what changed

out=$(realpath -m "${1:?the .apk to make}")
ntk=$(realpath "${2:?folder made by deps.sh}")/share/ntk
shift 2
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
sdk=${ANDROID_HOME:-$HOME/Android/Sdk}
newest() { printf '%s\n' "$1"/*[0-9]* | sort -V | tail -1; }
tools=$(newest "$sdk/build-tools")
platform=$sdk/platforms/android-$TARGET
ndk=${ANDROID_NDK_HOME:-$(newest "$sdk/ndk")}
strip=$(echo "$ndk"/toolchains/llvm/prebuilt/*/bin/llvm-strip)
work=$(mktemp -d "${TMPDIR:-/tmp}/nexopass-apk.XXXXXX")
trap 'rm -rf "$work"' EXIT
from=$PWD
cd "$work" && mkdir classes assets

for item; do  # paths are relative to where the script was called
  library=$(cd "$from" && realpath "${item#*=}")
  mkdir -p "lib/${item%%=*}"
  "$strip" --strip-unneeded -o "lib/${item%%=*}/libnexopass.so" "$library"
done

debuggable=false; [ "${NEXOPASS_DEBUG:-0}" = 1 ] && debuggable=true
sed -e "s/@VERSION@/$("$here/../version.sh")/; s/@CODE@/$("$here/../version.sh" android)/" \
  -e "s/@TARGET@/$TARGET/; s/@DEBUGGABLE@/$debuggable/" "$here/AndroidManifest.xml" >AndroidManifest.xml

mapfile -d '' sources < <(find "$ntk/java" "$here/java" -name '*.java' -print0)
javac -nowarn -Xlint:-options -Xlint:-deprecation --release 11 -cp "$platform/android.jar" -d classes "${sources[@]}"
mapfile -d '' classes < <(find classes -name '*.class' -print0)
java -cp "$tools/lib/d8.jar" com.android.tools.r8.D8 --release --lib "$platform/android.jar" --min-api 26 --output . "${classes[@]}"

cp -r "$ntk/fonts" assets/
"$tools/aapt2" compile --dir "$here/res" -o res.zip
"$tools/aapt2" link -I "$platform/android.jar" --manifest AndroidManifest.xml -A assets -o app.apk res.zip
jar --update --file app.apk --no-compress --no-manifest classes.dex lib  # Android maps them from the .apk
"$tools/zipalign" -f -P 16 4 app.apk aligned.apk

if [ -n "${NEXOPASS_KEYSTORE:-}" ]; then
  sign=(--ks "$NEXOPASS_KEYSTORE" --ks-pass env:NEXOPASS_KEYSTORE_PASSWORD --ks-key-alias "$NEXOPASS_KEY_ALIAS" --key-pass env:NEXOPASS_KEY_PASSWORD)
else
  key=$HOME/.android/debug.keystore
  if [ ! -f "$key" ]; then
    key=$work/debug.keystore  # CI: such an app is only for tests
    keytool -genkeypair -keystore "$key" -storepass android -keypass android -alias androiddebugkey \
      -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=Android Debug,O=Android,C=US" 2>/dev/null
  fi
  sign=(--ks "$key" --ks-pass pass:android)
fi
java -jar "$tools/lib/apksigner.jar" sign "${sign[@]}" --out signed.apk aligned.apk
java -jar "$tools/lib/apksigner.jar" verify signed.apk
mkdir -p "$(dirname "$out")" && mv signed.apk "$out"
echo "Made $out"
