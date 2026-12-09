#!/usr/bin/env bash
# Test of the default build (IPICO-188): a plain `make` with no target builds the release target probe_uni.
#
#   bash tools/test_check_default_build.sh
#
# Runs cmake -S firmware/probe -B <build dir> and make -C <build dir> (no target) in a fresh build directory outside
# the repository, asserts exit 0 for both and the existence of probe_uni.uf2, and prints the sizes of probe_uni.elf.
# Needs the Pico SDK and the Arm toolchain: source env.sh (PICO_SDK_PATH, PICO_TOOLCHAIN_PATH) is done here.
# Exit code 0: pass. Exit code 1: fail (the message names the step). Exit code 2: the environment is not set up.
set -u
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT" || exit 2

# shellcheck disable=SC1091
source "$ROOT/env.sh" || { echo "FAIL  env.sh cannot be sourced"; exit 2; }
if [ ! -d "${PICO_SDK_PATH:-}" ] || [ ! -d "${PICO_TOOLCHAIN_PATH:-}" ]; then
  echo "FAIL  PICO_SDK_PATH or PICO_TOOLCHAIN_PATH is not a folder (see env.sh)"
  exit 2
fi

BUILD="$(mktemp -d "${TMPDIR:-/tmp}/ipico-default-build.XXXXXX")"
trap 'rm -rf "$BUILD"' EXIT

if ! cmake -S "$ROOT/firmware/probe" -B "$BUILD" > "$BUILD/cmake.log" 2>&1; then
  echo "FAIL  cmake configure (see $BUILD/cmake.log)"
  tail -5 "$BUILD/cmake.log"
  exit 1
fi
echo "ok    cmake configure"

make -C "$BUILD" > "$BUILD/make.log" 2>&1
rc=$?
if [ "$rc" -ne 0 ]; then
  echo "FAIL  make with no target (exit $rc; see the log below)"
  grep -m5 'error' "$BUILD/make.log"
  exit 1
fi
echo "ok    make with no target"

if [ ! -f "$BUILD/probe_uni.uf2" ]; then
  echo "FAIL  probe_uni.uf2 is not in the default build"
  exit 1
fi
echo "ok    probe_uni.uf2 exists"

SIZE="$PICO_TOOLCHAIN_PATH/bin/arm-none-eabi-size"
if [ ! -x "$SIZE" ]; then
  echo "FAIL  arm-none-eabi-size not found at $SIZE"
  exit 2
fi
if [ ! -f "$BUILD/probe_uni.elf" ]; then
  echo "FAIL  probe_uni.elf is not in the default build"
  exit 1
fi
echo "size  probe_uni.elf (text data bss):"
"$SIZE" "$BUILD/probe_uni.elf"
echo "PASS  default build: probe_uni.uf2 and probe_uni.elf built"
exit 0
