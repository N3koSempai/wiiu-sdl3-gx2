#!/usr/bin/env bash
# Downloads the third-party sources this project builds against into external/ (which is not part of the repository).
# Every item is pinned to an exact commit or a SHA-256, so a fresh clone builds the same thing the maintainers tested.
# Safe to run again: what is already there at the right version is left alone; nothing is ever overwritten.
#
#   tools/fetch-externals.sh              # SDL, WiiUModuleSystem, CafeGLSL (Linux x86_64 build)
#   tools/fetch-externals.sh --examples   # ... and SDL_gpu_examples (only for examples/gpu_examples)
#   EXTERNAL_DIR=/some/dir tools/fetch-externals.sh      # fetch somewhere else (used by the checks)
#
# What each is for:
#   SDL                 the Wii U port of SDL3 (dborth/SDL wut-port plus fixes not merged yet)  -> tools/build-sdl.sh
#   WiiUModuleSystem    WUMS: the library and rules that build Aroma modules (.wms)            -> tools/install-wums.sh
#   CafeGLSL (release)  glslcompiler, the GLSL -> .gsh compiler on the PC                      -> tools/wiiu-shaderc
#   SDL_gpu_examples    the public SDL_gpu examples, to test the driver                        -> tools/fetch-gpu-examples.sh
#
# Needs: git, curl, tar with xz support, sha256sum.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
EXT="${EXTERNAL_DIR:-$ROOT/external}"
mkdir -p "$EXT"

# ---- pinned versions (change them together with docs/THIRD_PARTY_LICENSES.md) ----------------------------------------------
SDL_URL=https://github.com/N3koSempai/SDL.git;                SDL_SHA=fcb3e295c856e3c0eb052f0a6618e420c8ce3491   # dborth wut-port ca2f248 + the fixes of docs/notes-es/PR_RENDER.md, SDL 3.4.19
WUMS_URL=https://github.com/wiiu-env/WiiUModuleSystem.git;    WUMS_SHA=2f0b0303509bbf22bf06747778b5640d6f1c1830  # WUMS 0.3.6
EXAMPLES_URL=https://github.com/TheSpydog/SDL_gpu_examples.git; EXAMPLES_SHA=c20307e1aa39990ccf338069fbe450de67c4f270
CAFE_VER=1.0.0-rc1
CAFE_FILE="cafeglsl-$CAFE_VER-linux-x86_64.tar.xz"
CAFE_URL="https://github.com/Exzap/CafeGLSL/releases/download/v$CAFE_VER/$CAFE_FILE"
CAFE_SHA256=fdbd561539080f1db74ec3f248edee4e1988d329a4d20f2273c72adf55015f97

fetch_git() {   # name url sha
  local name=$1 url=$2 sha=$3 dir="$EXT/$1"
  if [ -d "$dir/.git" ]; then
    local have; have=$(git -C "$dir" rev-parse HEAD 2>/dev/null || true)
    if [ "$have" = "$sha" ]; then echo "ok       $name already at ${sha:0:7}"; return 0; fi
    echo "WARNING  $name exists at ${have:0:7}, expected ${sha:0:7}: left untouched (delete $dir to fetch the pinned version)"; return 0
  fi
  [ -e "$dir" ] && { echo "ERROR    $dir exists and is not a git checkout: left untouched"; return 1; }
  echo "fetching $name @ ${sha:0:7}"
  mkdir -p "$dir"
  git -C "$dir" init -q
  git -C "$dir" remote add origin "$url"
  git -C "$dir" fetch -q --depth 1 origin "$sha"
  git -C "$dir" checkout -q FETCH_HEAD
  [ "$(git -C "$dir" rev-parse HEAD)" = "$sha" ] || { echo "ERROR    $name: got a different commit"; return 1; }
}

fetch_cafeglsl() {
  local base="$EXT/cafeglsl-release" tar="$EXT/cafeglsl-release/$CAFE_FILE"
  local bin="$base/linux/cafeglsl-$CAFE_VER-linux-x86_64/bin/glslcompiler"
  if [ -x "$bin" ]; then echo "ok       CafeGLSL $CAFE_VER already extracted"; return 0; fi
  mkdir -p "$base/linux"
  if [ ! -f "$tar" ]; then
    echo "fetching CafeGLSL $CAFE_VER (Linux x86_64)"
    curl -fL --retry 3 -sS -o "$tar.part" "$CAFE_URL"
    mv "$tar.part" "$tar"
  fi
  echo "$CAFE_SHA256  $tar" | sha256sum -c --quiet - || { echo "ERROR    CafeGLSL: SHA-256 does not match; not extracting"; rm -f "$tar"; return 1; }
  tar -xJf "$tar" -C "$base/linux"
  [ -x "$bin" ] || { echo "ERROR    CafeGLSL: $bin missing after extraction"; return 1; }
}

want_examples=0
for a in "$@"; do case "$a" in --examples) want_examples=1;; -h|--help) sed -n 2,19p "$0"; exit 0;; *) echo "unknown option: $a"; exit 1;; esac; done

fetch_git SDL              "$SDL_URL"  "$SDL_SHA"
fetch_git WiiUModuleSystem "$WUMS_URL" "$WUMS_SHA"
fetch_cafeglsl
[ $want_examples -eq 1 ] && fetch_git SDL_gpu_examples "$EXAMPLES_URL" "$EXAMPLES_SHA"
echo "done: $EXT"
