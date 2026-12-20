#!/usr/bin/env bash
# Cadena H1: GLSL 450 (convención SDL_gpu) -> SPIR-V (glslang) -> GLSL 330 (SPIRV-Cross)
# -> .gsh en modo BLOCK (CafeGLSL) -> src/shaders_gsh.h
set -euo pipefail
cd "$(dirname "$0")"
GLSLC="${GLSLCOMPILER:-../../external/cafeglsl-release/linux/cafeglsl-1.0.0-rc1-linux-x86_64/bin/glslcompiler}"
SC="${SPIRVCROSS:-$HOME/.local/opt/spirv-cross/usr/bin/spirv-cross}"
O=shaders/out; mkdir -p "$O"
glslangValidator -V shaders/sdlgpu.vert -o "$O/v.spv" >/dev/null
glslangValidator -V shaders/sdlgpu.frag -o "$O/f.spv" >/dev/null
spirv-val "$O/v.spv"; spirv-val "$O/f.spv"
"$SC" "$O/v.spv" --version 330 --no-es --output "$O/v.glsl"
"$SC" "$O/f.spv" --version 330 --no-es --output "$O/f.glsl"
"$GLSLC" --uniform-mode block -vs "$O/v.glsl" -ps "$O/f.glsl" -o "$O/shaders.gsh"
{
  echo "/* Generado por build_shaders.sh: no editar. */"
  xxd -i "$O/shaders.gsh" | sed -e 's/^unsigned char .*\[\]/static unsigned char shaders_gsh[] __attribute__((aligned(64)))/' -e '/_len = /d'
  echo "static const unsigned int shaders_gsh_len = sizeof(shaders_gsh);"
} > src/shaders_gsh.h
