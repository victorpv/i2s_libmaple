#!/usr/bin/env bash
#
# Host tests for the parts that need no STM32: the zero-copy half handshake in
# mp3_zero_copy.h (which half each DMA event hands back, two frames per mono
# half, the underrun count, and that the half the DMA is playing is never
# written). Compiles with the host compiler and runs.
#
# Usage: ci/host-tests.sh
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
CXX="${CXX:-g++}"

BIN="$(mktemp)"
trap 'rm -f "$BIN"' EXIT

echo "==> host tests (zero-copy handshake)"
echo "==> compiler: $("$CXX" --version | head -1)"
"$CXX" -std=gnu++14 -O1 -g -Wall -Wextra -Werror \
    -I"$REPO_ROOT" -o "$BIN" "$REPO_ROOT/ci/zero-copy-test.cpp"
"$BIN"
