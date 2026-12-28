#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Prints the version: "version.sh" 26.12.03, "version.sh msi" 26.12.300,
# "version.sh android" 26120300. The last two numbers leave room for patches:
# installers compare three fields only, Android one number.
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
version=$(tr -d '[:space:]' <"$here/../resources/nexopass-version.txt")
[[ $version =~ ^([0-9]{2})\.(0[1-9]|1[0-2])\.([0-9]{2})(\.([0-9]{2}))?$ ]] || { echo "Bad version $version" >&2; exit 1; }
year=$((10#${BASH_REMATCH[1]})) month=$((10#${BASH_REMATCH[2]}))
build=$((10#${BASH_REMATCH[3]} * 100 + 10#${BASH_REMATCH[5]:-0}))
case ${1:-} in
  "") echo "$version" ;;
  msi) echo "$year.$month.$build" ;;
  android) echo $((year * 1000000 + month * 10000 + build)) ;;
  *) echo "Unknown form $1" >&2; exit 1 ;;
esac
