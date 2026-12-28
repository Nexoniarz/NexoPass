#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Runs a program with a software TPM (swtpm) in a folder of its own.
set -euo pipefail
dir=$(mktemp -d "${TMPDIR:-/tmp}/nexopass-tpm.XXXXXX")
trap 'kill "${pid:-}" 2>/dev/null || true; rm -rf "$dir"' EXIT
"${SWTPM:-swtpm}" socket --tpm2 --tpmstate "dir=$dir" --server "type=unixio,path=$dir/tpm" \
  --flags not-need-init,startup-clear >"$dir/log" 2>&1 &
pid=$!
for _ in $(seq 100); do
  [ -S "$dir/tpm" ] && break
  kill -0 "$pid" 2>/dev/null || { cat "$dir/log"; exit 1; }
  sleep 0.05
done
NEXOPASS_TEST_TPM="$dir/tpm" "$@"
