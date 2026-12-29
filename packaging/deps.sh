#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Nexoniarz
#
# Builds what NexoPass is linked with, from pinned sources:
#
#   packaging/deps.sh linux|windows|android-arm64-v8a|android-x86_64 PREFIX
#
# "windows" needs llvm-mingw in PATH, Android the SDK with its NDK. Then
# configure NexoPass with -DCMAKE_PREFIX_PATH=PREFIX (see packaging/README.md).
# NTK_SOURCE=folder uses that NTK instead of the pinned one.
set -euo pipefail

readonly BOTAN_VERSION=3.14.1
readonly BOTAN_SHA256=5b85cba0f014d344eb8e9919aee0a3bdc31e16acb05816410025be9bee1e0930
readonly ZLIB_VERSION=1.4
readonly ZLIB_SHA256=4f11c512053d7bab8d9e9b89bde3575add3e4c50a383b42ef6cb837035fc5a7c
readonly NTK_COMMIT=f84a19dc97a86c94b9c664686cca03231f9a3925

target=${1:?linux, windows, android-arm64-v8a or android-x86_64}
prefix=$(mkdir -p "${2:?where to install}" && cd "$2" && pwd)
jobs=$(getconf _NPROCESSORS_ONLN)
work=$(mktemp -d "${TMPDIR:-/tmp}/nexopass-deps.XXXXXX")
trap 'rm -rf "$work"' EXIT

# download URL SHA256 FOLDER
download() {
  curl -sSfL --retry 3 -o "$work/archive" "$1"
  echo "$2  $work/archive" | sha256sum -c --quiet
  mkdir "$3"
  tar -xf "$work/archive" -C "$3" --strip-components=1
}

cmake_flags=(-G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_INSTALL_PREFIX=$prefix" "-DCMAKE_PREFIX_PATH=$prefix" -DCMAKE_INSTALL_LIBDIR=lib)
# Only what NexoPass uses: less code that can have holes.
modules=argon2,aes,gcm,cfb,sha1,sha2_32,hmac,hkdf,system_rng,base64,hex
x86_modules=argon2_simd64,argon2_simd4x64,aes_hwaes,aes_vperm,ghash_cpu,ghash_vperm
botan_flags=()
case $target in
  linux) modules+=,$x86_modules ;;
  windows)
    modules+=,$x86_modules
    cxx=x86_64-w64-mingw32-clang++
    cmake_flags+=(-DCMAKE_SYSTEM_NAME=Windows "-DCMAKE_CXX_COMPILER=$cxx" -DCMAKE_C_COMPILER=x86_64-w64-mingw32-clang
      -DCMAKE_RC_COMPILER=x86_64-w64-mingw32-windres -DCMAKE_EXE_LINKER_FLAGS=-static)
    botan_flags+=(--os=mingw --cpu=x86_64 --cc=clang "--cc-bin=$cxx" --ar-command=llvm-ar)
    ;;
  android-*)
    abi=${target#android-}
    sdk=${ANDROID_HOME:-$HOME/Android/Sdk}
    ndk=${ANDROID_NDK_HOME:-$(printf '%s\n' "$sdk"/ndk/* | sort -V | tail -1)}
    bin=$(echo "$ndk"/toolchains/llvm/prebuilt/*/bin)
    case $abi in
      arm64-v8a) triple=aarch64-linux-android26 cpu=arm64; modules+=,argon2_simd64,aes_hwaes,aes_vperm,ghash_cpu,ghash_vperm ;;
      x86_64) triple=x86_64-linux-android26 cpu=x86_64; modules+=,$x86_modules ;;
      *) echo "Unknown processor $abi" >&2; exit 1 ;;
    esac
    cmake_flags+=("-DCMAKE_TOOLCHAIN_FILE=$ndk/build/cmake/android.toolchain.cmake" "-DANDROID_ABI=$abi"
      -DANDROID_PLATFORM=26 -DANDROID_STL=c++_static -DCMAKE_FIND_ROOT_PATH="$prefix")
    botan_flags+=(--os=android "--cpu=$cpu" --cc=clang "--cc-bin=$bin/$triple-clang++" "--ar-command=$bin/llvm-ar")
    ;;
  *) echo "Unknown target $target" >&2; exit 1 ;;
esac

download "https://botan.randombit.net/releases/Botan-$BOTAN_VERSION.tar.xz" "$BOTAN_SHA256" "$work/botan"
if [ "$target" = windows ]; then
  download "https://github.com/madler/zlib/releases/download/v$ZLIB_VERSION/zlib-$ZLIB_VERSION.tar.xz" "$ZLIB_SHA256" "$work/zlib"
fi
ntk=${NTK_SOURCE:-}
if [ -z "$ntk" ]; then
  ntk=$work/ntk
  git init -q "$ntk"
  git -C "$ntk" fetch -q --depth 1 https://github.com/Nexoniarz/novatoolkit.git "$NTK_COMMIT"
  git -C "$ntk" -c advice.detachedHead=false checkout -q FETCH_HEAD
fi

(
  cd "$work/botan"
  python3 configure.py "--prefix=$prefix" --minimized-build "--enable-modules=$modules" --disable-shared-library \
    --without-documentation --build-targets=static "${botan_flags[@]}" >"$work/botan.log" 2>&1 &&
    make -j"$jobs" >>"$work/botan.log" 2>&1 && make install >>"$work/botan.log" 2>&1
) || { tail -40 "$work/botan.log"; exit 1; }

# cmake_install SOURCE FLAG...
cmake_install() {
  local source=$1 build=$work/build-${1##*/}
  shift
  { cmake -S "$source" -B "$build" "${cmake_flags[@]}" "$@" && cmake --build "$build" && cmake --install "$build"; } \
    >"$work/log" 2>&1 || { tail -60 "$work/log"; exit 1; }
}
if [ "$target" = windows ]; then
  cmake_install "$work/zlib" -DZLIB_BUILD_TESTING=OFF -DZLIB_BUILD_SHARED=OFF
fi
off=()
for part in TEST FLUID NUID EXAMPLES UNIT_TESTS GL VULKAN FORMS NTK_OPTIONS HTML_DOCS; do off+=("-DNTK_BUILD_$part=OFF"); done
cmake_install "$ntk" "${off[@]}"
echo "Ready: -DCMAKE_PREFIX_PATH=$prefix"
