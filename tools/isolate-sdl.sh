#!/usr/bin/env bash
# Crea workspace/sdl_build/libSDL3_iso.a: libSDL3.a con el estado global de SDL aislado (ver tools/isolate-object.sh).
set -euo pipefail
cd "$(dirname "$0")/.."
. "$(dirname "${BASH_SOURCE[0]}")/wiiu-env.sh"
AR="$DEVKITPPC/bin/powerpc-eabi-ar"; T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
mkdir "$T/in" "$T/out"; (cd "$T/in" && "$AR" x "$OLDPWD/workspace/sdl_build/libSDL3.a")
for o in "$T"/in/*.o; do tools/isolate-object.sh "$o" "$T/out/$(basename "$o")"; done
rm -f workspace/sdl_build/libSDL3_iso.a; "$AR" rcs workspace/sdl_build/libSDL3_iso.a "$T"/out/*.o
ls -l workspace/sdl_build/libSDL3_iso.a
