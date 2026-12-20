#!/usr/bin/env bash
# CMake for Wii U with devkitPro's CMake, without polluting your shell.
#
#   tools/wiiu-cmake.sh -B build -S .        # configure
#   tools/wiiu-cmake.sh --build build        # build
#
# Two things this wrapper takes care of, both verified the hard way:
#  1. -DCMAKE_SYSTEM_NAME=CafeOS is required. Without it devkitPro falls back to
#     the Generic-dkP platform: wut.specs and the wut include dirs are never
#     applied, the link fails to find _start and elf2rpl aborts.
#  2. wiiuvars.sh is deliberately NOT sourced: its -specs=wut.specs LDFLAGS
#     collide with the one WiiU.cmake adds and gcc aborts with
#     "attempt to rename spec 'link' to already defined spec 'old_link'".
set -euo pipefail
. "$(dirname "${BASH_SOURCE[0]}")/wiiu-env.sh"
if [ "${1:-}" = "--build" ]; then
  shift
  exec cmake --build "$@"
fi
exec powerpc-eabi-cmake -DCMAKE_SYSTEM_NAME=CafeOS "$@"
