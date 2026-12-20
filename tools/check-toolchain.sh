#!/usr/bin/env bash
# Toolchain verification for the Wii U home install. Run it and paste the output.
#   tools/check-toolchain.sh
set -u
. "$(dirname "${BASH_SOURCE[0]}")/wiiu-env.sh"

fail=0
chk() { # chk "<label>" <command...>
  local label="$1"; shift
  if out=$("$@" 2>&1); then
    printf 'OK   %-28s %s\n' "$label" "$(echo "$out" | head -1)"
  else
    printf 'FAIL %-28s %s\n' "$label" "$(echo "$out" | head -1)"; fail=1
  fi
}

echo "DEVKITPRO=$DEVKITPRO"
chk "powerpc-eabi-gcc" powerpc-eabi-gcc --version
chk "powerpc-eabi-g++" powerpc-eabi-g++ --version
for t in elf2rpl wuhbtool rplexportgen rplimportgen readrpl bin2s; do
  chk "$t" command -v "$t"
done
[ -f "$DEVKITPRO/wut/include/coreinit.h" ]      && echo "OK   wut headers" || { echo "FAIL wut headers"; fail=1; }
[ -f "$DEVKITPRO/wut/lib/libwut.a" ]            && echo "OK   libwut.a" || { echo "FAIL libwut.a"; fail=1; }
[ -f "$DEVKITPRO/wut/share/wut.specs" ]         && echo "OK   wut.specs" || { echo "FAIL wut.specs"; fail=1; }
[ -f "$DEVKITPRO/wums/include/wums.h" ]         && echo "OK   wums headers" || { echo "FAIL wums headers"; fail=1; }
[ -f "$DEVKITPRO/wums/lib/libwums.a" ]          && echo "OK   libwums.a" || { echo "FAIL libwums.a"; fail=1; }
[ -f "$DEVKITPRO/wums/share/wums_rules" ]       && echo "OK   wums_rules" || { echo "FAIL wums_rules"; fail=1; }
grep -q "printf '\\\\257\\\\376'" "$DEVKITPRO/wums/share/wums_rules" \
  && echo "OK   wums_rules stamp uses octal (dash-safe)" \
  || { echo "FAIL wums_rules stamp: dash would write literal \\x (invalid .wms)"; fail=1; }
ls "$DEVKITPRO/portlibs/wiiu/lib"/libSDL2.a >/dev/null 2>&1 && echo "OK   wiiu portlibs (SDL2)" || echo "WARN no libSDL2.a in wiiu portlibs"
ls "$DEVKITPRO/portlibs/ppc/lib"/libz.a   >/dev/null 2>&1 && echo "OK   ppc portlibs (zlib/libpng/...)" || echo "WARN no libz.a in ppc portlibs"
if [ -f "$DEVKITPRO/portlibs/wiiu/lib/libSDL3.a" ]; then
  v=$(grep -hE "SDL_(MAJOR|MINOR|MICRO)_VERSION " "$DEVKITPRO/portlibs/wiiu/include/SDL3/SDL_version.h" \
      | awk '{printf "%s.", $3}' | tr -d '\n'); v=${v%.}
  echo "OK   SDL3 (libSDL3.a, version $v)"
else
  echo "WARN SDL3 not installed (build it with tools/build-sdl.sh; see docs/GETTING_STARTED.md)"
fi
[ -f "$DEVKITPRO/portlibs/wiiu/lib/cmake/SDL3/SDL3Config.cmake" ] \
  && echo "OK   SDL3 cmake config (find_package(SDL3))" \
  || echo "WARN no SDL3Config.cmake"

exit $fail
