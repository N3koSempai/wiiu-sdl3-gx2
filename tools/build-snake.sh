#!/usr/bin/env bash
# Builds the Snake example in its two variants (see examples/snake/README.md):
#   workspace/snake/snake.wuhb        for a real Wii U
#   workspace/snake/snake-cemu.wuhb   for Cemu (sets SDL_GPU_GX2_UBO_INVALIDATE=perpush, which Cemu needs)
# Snake draws through SDL's "gpu" render driver, so it needs the SDL built by tools/enable-render-gpu.sh; that is run here if missing.
set -euo pipefail
cd "$(dirname "$0")/.."
. "$(dirname "${BASH_SOURCE[0]}")/wiiu-env.sh"
[ -f workspace/sdl_build_rgpu/libSDL3.a ] || tools/enable-render-gpu.sh
mkdir -p workspace/snake
for variant in console cemu; do
  flag=OFF; out=snake.wuhb
  [ "$variant" = cemu ] && { flag=ON; out=snake-cemu.wuhb; }
  tools/wiiu-cmake.sh -S examples/snake -B "workspace/snake_$variant" -DSNAKE_CEMU=$flag >/dev/null
  cmake --build "workspace/snake_$variant" 2>&1 | grep -E "error|warning" || true
  cp "workspace/snake_$variant/snake.wuhb" "workspace/snake/$out"
done
ls -l workspace/snake/*.wuhb
