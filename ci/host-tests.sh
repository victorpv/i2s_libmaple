#!/usr/bin/env bash
#
# Host tests for the parts that need no STM32:
#
#   1. the zero-copy half handshake in mp3_zero_copy.h: which half each DMA event
#      hands back, two frames per mono half, the underrun count, and that the
#      half the DMA is playing is never written;
#   2. the decoder itself, built for the PC: two Adafruit_MP3 objects decode the
#      same MP3 independently and do not disturb each other (ci/instance-test.cpp).
#
# Compiles with the host compiler and runs.
#
# Usage: ci/host-tests.sh
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
CXX="${CXX:-g++}"
DECODER="$REPO_ROOT/Adafruit_MP3/src"

BIN="$(mktemp)"
BIN2="$(mktemp)"
trap 'rm -f "$BIN" "$BIN2"' EXIT

echo "==> host tests (zero-copy handshake)"
echo "==> compiler: $("$CXX" --version | head -1)"
"$CXX" -std=gnu++14 -O1 -g -Wall -Wextra -Werror \
    -I"$REPO_ROOT" -o "$BIN" "$REPO_ROOT/ci/zero-copy-test.cpp"
"$BIN"

echo "==> host tests (per-instance decoder state)"
# The decoder sources are portable, but three things are target-specific: the
# Arduino.h definition, a few macros from assembly.h, and the polyphase filter,
# which is ARM assembly on the target and the C version (polyphase.cpp.bak) here.
# ci/arduino-stub/ and ci/host-shim.h supply the first two. None of this is part
# of the STM32F1 build.
"$CXX" -std=gnu++14 -O1 -g -w \
    -include "$REPO_ROOT/ci/host-shim.h" \
    -I"$REPO_ROOT/ci/arduino-stub" -I"$DECODER" \
    -I"$REPO_ROOT/Adafruit_MP3/examples/play_from_header" \
    -o "$BIN2" "$REPO_ROOT/ci/instance-test.cpp" "$DECODER"/*.cpp \
    -x c++ "$DECODER/polyphase.cpp.bak"
"$BIN2"
