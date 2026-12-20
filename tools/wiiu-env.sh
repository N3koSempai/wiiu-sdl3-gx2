#!/usr/bin/env bash
# Entry point for the Wii U toolchain in this project (home install, no sudo).
#
#   . tools/wiiu-env.sh            -> paths only (DEVKITPRO, DEVKITPPC, PATH)
#   . tools/wiiu-env.sh --full     -> full cross env (CC/CXX/CFLAGS/LDFLAGS/LIBS)
#
# The toolchain lives in $HOME/devkitpro (devkitPPC 16.2.0 + wut + libogc +
# portlibs + wums 0.3.6), installed without pacman or root: the official image was copied into $HOME,
# because the package server was not reachable from the development network.
. "$HOME/devkitpro/wiiu-env.sh"
if [ "${1:-}" = "--full" ]; then
  . "$DEVKITPRO/wiiuvars.sh"
fi
