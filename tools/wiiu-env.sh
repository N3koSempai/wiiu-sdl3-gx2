#!/usr/bin/env bash
# Entry point for the Wii U toolchain in this project. Self-contained: it needs only a devkitPro installation with devkitPPC and wut.
#
#   . tools/wiiu-env.sh            -> paths only (DEVKITPRO, DEVKITPPC, WUT_ROOT, WUMS_ROOT, PATH)
#   . tools/wiiu-env.sh --full     -> full cross environment (CC/CXX/CFLAGS/LDFLAGS/LIBS, from devkitPro's wiiuvars.sh)
#
# devkitPro is looked for in this order: $DEVKITPRO if it is set, /opt/devkitpro (the standard place, pacman), $HOME/devkitpro
# (a home install without root). Only paths are exported without --full, so that sourcing this in an interactive shell does not
# break native builds.

if [ -z "${DEVKITPRO:-}" ]; then
  for _d in /opt/devkitpro "$HOME/devkitpro"; do
    if [ -d "$_d/devkitPPC" ]; then DEVKITPRO="$_d"; break; fi
  done
  unset _d
fi
if [ -z "${DEVKITPRO:-}" ] || [ ! -d "$DEVKITPRO/devkitPPC" ]; then
  echo "wiiu-env: devkitPro with devkitPPC was not found (looked in \$DEVKITPRO, /opt/devkitpro and \$HOME/devkitpro)." >&2
  echo "          Install it from https://devkitpro.org/wiki/Getting_Started and set DEVKITPRO if it is somewhere else." >&2
  return 1 2>/dev/null || exit 1
fi

export DEVKITPRO
export DEVKITPPC="$DEVKITPRO/devkitPPC"
export PORTLIBS_ROOT="$DEVKITPRO/portlibs"
export WUT_ROOT="$DEVKITPRO/wut"
export WUMS_ROOT="$DEVKITPRO/wums"
for _d in "$DEVKITPRO/tools/bin" "$DEVKITPPC/bin" "$DEVKITPRO/portlibs/wiiu/bin" "$DEVKITPRO/portlibs/ppc/bin"; do
  case ":$PATH:" in
    *":$_d:"*) ;;
    *) PATH="$_d:$PATH" ;;
  esac
done
unset _d
export PATH

if [ "${1:-}" = "--full" ]; then
  . "$DEVKITPRO/wiiuvars.sh"
fi
