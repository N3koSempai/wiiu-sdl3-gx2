#!/usr/bin/env bash
# Builds the static portlib "wiiu-sdl3-gx2": SDL 3.4.19 (wut-port plus pending fixes) + our SDL_gpu->GX2 driver, in ONE libSDL3.a.
# The result is staged in workspace/portlib/stage (it does NOT touch $DEVKITPRO) and packed as a tarball laid out for
# /opt/devkitpro/portlibs/wiiu. An app that links it needs no project paths: -I<prefix>/include -L<prefix>/lib -lSDL3 -lm -lwut.
#
#   tools/build-portlib.sh          # builds SDL (tools/build-sdl.sh) if needed, then stages and packs
set -euo pipefail
cd "$(dirname "$0")/.."
. "$(dirname "${BASH_SOURCE[0]}")/wiiu-env.sh"

PKGNAME=wiiu-sdl3-gx2
PKGVER=${PKGVER:-1.0.4}          # version of THIS package (the project's own); keep in sync with packaging/wiiu-sdl3-gx2/PKGBUILD
PKGREL=${PKGREL:-1}
[ -f workspace/sdl_build/libSDL3.a ] || tools/build-sdl.sh
SDL_VERSION=$(sed -n '/^Version:/{s/^Version: *//p;q}' workspace/sdl_build/sdl3.pc)   # version of the SDL it contains

OUT=workspace/portlib
STAGE=$OUT/stage
PREFIX_REL=opt/devkitpro/portlibs/wiiu          # where the package installs, relative to /
PREFIX=$STAGE/$PREFIX_REL
rm -rf "$STAGE"; mkdir -p "$PREFIX" "$OUT/obj"

# 1. SDL's own install (headers, libSDL3.a, cmake config, pkg-config), exactly as built by tools/build-sdl.sh
cmake --install workspace/sdl_build --prefix "$PWD/$PREFIX" >/dev/null
# SDL writes into sdl3.pc the prefix it was installed with, i.e. our staging directory. A package must say where it will really live.
sed -i "s|^prefix=.*|prefix=/$PREFIX_REL|" "$PREFIX/lib/pkgconfig/sdl3.pc"

SDLSRC=external/SDL
# 2. The GX2 SDL_gpu backend is part of SDL itself (src/gpu/gx2, built into libSDL3.a), so nothing else is added to the archive.

# Release hygiene: the debug info records the absolute paths of the machine that built the library (home folder, toolchain location).
# A published package must not carry them, so strip the debug sections (symbols stay, so linking and backtraces still work).
"$DEVKITPPC/bin/powerpc-eabi-strip" --strip-debug "$PREFIX/lib/libSDL3.a" "$PREFIX/lib/libSDL3_test.a" 2>/dev/null
# Check EVERY file of the package (text and binary) for a path of this machine. (-l lists files and stops at the first hit in each, no pipes that could SIGPIPE.)
# (Only THIS machine's paths: a generic "/home/" would also flag SDL's own documentation, which has example paths and URLs with that text.)
leaks="$(grep -rlF -e "$PWD" -e "$HOME/" "$STAGE" 2>/dev/null | sort -u || true)"
if [ -n "$leaks" ]; then
  echo "ERROR: the package contains a path of the build machine, in:" >&2; echo "$leaks" | sed "s|^|  |" >&2; exit 1
fi

# 3. Licenses and a note about what this package is
mkdir -p "$PREFIX/share/licenses/$PKGNAME"
cp LICENSE "$PREFIX/share/licenses/$PKGNAME/LICENSE"   # this project (zlib)
cp "$SDLSRC/LICENSE.txt" "$PREFIX/share/licenses/$PKGNAME/LICENSE-SDL.txt" 2>/dev/null || cp "$SDLSRC"/LICEN[CS]E* "$PREFIX/share/licenses/$PKGNAME/" 2>/dev/null || true
cat > "$PREFIX/share/licenses/$PKGNAME/README" <<EOF
$PKGNAME $PKGVER-$PKGREL
Contains SDL $SDL_VERSION (dborth/SDL wut-port plus fixes not merged yet), which includes the SDL_gpu backend on top of GX2.
It replaces the stock wiiu-sdl3 library (provides/conflicts wiiu-sdl3): same API and file names, with SDL_gpu available.
EOF

# 4. Tarball laid out for /
TAR=$OUT/$PKGNAME-$PKGVER-$PKGREL.tar.gz
tar -C "$STAGE" -czf "$TAR" "$PREFIX_REL"
echo "staged: $PREFIX"
echo "package: $TAR ($(du -h "$TAR" | cut -f1))"
$DEVKITPPC/bin/powerpc-eabi-nm -A "$PREFIX/lib/libSDL3.a" 2>/dev/null | grep -E "gx2_driver.o:.*D GX2Driver"
