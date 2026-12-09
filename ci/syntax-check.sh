#!/usr/bin/env bash
#
# Compile gate for I2S.cpp against the libmaple-based STM32 core
# (Roger Clark's Arduino_STM32), which is *not* the STM32 HAL core.
#
# A full ARM build needs arm-none-eabi-g++ and a complete core install, so this
# prefers that when it is available and otherwise falls back to a host-side C++
# syntax check (-fsyntax-only) against the same headers. The fallback still
# catches every type, declaration and overload error; it does not attempt ARM
# code generation or linking.
#
# Environment overrides:
#   CORE_REPO  git URL of the core (default: rogerclarkmelbourne/Arduino_STM32)
#   CORE_REF   branch/tag to build against (default: master)
#   CORE_DIR   existing checkout to use instead of cloning
#   WORK       scratch directory (default: .ci)
#
# Usage: ci/syntax-check.sh
set -euo pipefail

CORE_REPO="${CORE_REPO:-https://github.com/rogerclarkmelbourne/Arduino_STM32.git}"
CORE_REF="${CORE_REF:-master}"
WORK="${WORK:-.ci}"
REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
CORE_DIR="${CORE_DIR:-$WORK/Arduino_STM32}"

if [ ! -d "$CORE_DIR/system" ] && [ ! -d "$CORE_DIR/STM32F1/system" ]; then
    echo "==> fetching core: $CORE_REPO @ $CORE_REF"
    mkdir -p "$(dirname "$CORE_DIR")"
    git clone --depth 1 --branch "$CORE_REF" "$CORE_REPO" "$CORE_DIR"
fi

# Arduino_STM32 nests everything under STM32F1/; other forks keep the same
# layout at the repository root. Accept either.
CORE_ROOT=""
for d in "$CORE_DIR" "$CORE_DIR/STM32F1"; do
    if [ -d "$d/system/libmaple/include" ]; then CORE_ROOT="$d"; break; fi
done
if [ -z "$CORE_ROOT" ]; then
    echo "error: could not find system/libmaple/include under $CORE_DIR" >&2
    exit 1
fi

# Target selection: every variant built here is a high-density part, so the
# BOARD_HAVE_SPI3 / I2S3 code paths are compiled and checked. Low-density parts
# (maple_mini, the C8 family) are deliberately not built: this library has never
# compiled without SPI3 -- BOARD_HAVE_SPI3 is always *defined* in the core, so
# `#ifdef BOARD_HAVE_SPI3` does not guard anything -- and making it do so is a
# separate portability change, not part of this gate.
VARIANT="${VARIANT:-generic_stm32f103v}"
MCU="${MCU:-MCU_STM32F103VE}"

# A hand-written list of top-level directories is not enough: libmaple keeps the
# per-series headers under <series>/include/series, and boards.h includes
# "series/usart.h" from there. Only the F1 series may be on the path -- the
# stm32f2/stm32f4 copies of that header shadow it and do not compile here.
INCLUDES=(
    -I"$CORE_ROOT/cores/maple"
    -I"$CORE_ROOT/variants/$VARIANT"
    -I"$REPO_ROOT"
)
for dir in "$CORE_ROOT/system/libmaple/include" "$CORE_ROOT/system/libmaple" \
           "$CORE_ROOT/system/libmaple/stm32f1/include"; do
    [ -d "$dir" ] && INCLUDES+=(-I"$dir")
done
DEFINES=(-DF_CPU=72000000 -DARDUINO=100 -D__STM32F1__ -D"$MCU")
SOURCES=("$REPO_ROOT/I2S.cpp")

echo "==> core:    $CORE_ROOT"
echo "==> variant: $VARIANT ($MCU)"

if command -v arm-none-eabi-g++ >/dev/null 2>&1; then
    echo "==> compiler: arm-none-eabi-g++ (ARM syntax check)"
    arm-none-eabi-g++ -std=gnu++14 -fsyntax-only -mcpu=cortex-m3 -mthumb \
        "${DEFINES[@]}" "${INCLUDES[@]}" "${SOURCES[@]}"
    echo "PASS"
    exit 0
fi

echo "==> compiler: host g++ fallback (no ARM toolchain found)"
LOG="$(mktemp)"
set +e
g++ -std=gnu++14 -fsyntax-only "${DEFINES[@]}" "${INCLUDES[@]}" "${SOURCES[@]}" >"$LOG" 2>&1
status=$?
set -e

if [ "$status" -eq 0 ]; then
    echo "PASS"
    rm -f "$LOG"
    exit 0
fi

# On a 64-bit host, libmaple's bitband.h casts a pointer to a 32-bit integer and
# trips -Werror-style precision diagnostics. That is an artifact of checking
# 32-bit-targeted headers on x86_64, not a defect in this library.
STRAY="$(grep 'error:' "$LOG" | grep -v 'bitband\.h' || true)"
if [ -n "$STRAY" ]; then
    echo "FAIL"
    echo "$STRAY"
    rm -f "$LOG"
    exit 1
fi

echo "PASS (only the known 64-bit-host bitband.h artifact)"
rm -f "$LOG"
