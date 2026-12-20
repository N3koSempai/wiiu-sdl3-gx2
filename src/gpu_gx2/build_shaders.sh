#!/usr/bin/env bash
# Shaders internos del driver (Blit/GenerateMipmaps): GLSL 450 -> SPIR-V -> GLSL 330 -> .gsh (BLOCK) -> blit_gsh.h
set -euo pipefail
cd "$(dirname "$0")"
GLSLC="${GLSLCOMPILER:-../../external/cafeglsl-release/linux/cafeglsl-1.0.0-rc1-linux-x86_64/bin/glslcompiler}"
SC="${SPIRVCROSS:-$HOME/.local/opt/spirv-cross/usr/bin/spirv-cross}"
O=shaders/out; mkdir -p "$O"
for n in blit blit_arr blit_vol blit_cube; do
  glslangValidator -V shaders/blit.vert -o "$O/$n.v.spv" >/dev/null
  glslangValidator -V shaders/$n.frag -o "$O/$n.f.spv" >/dev/null
  "$SC" "$O/$n.v.spv" --version 330 --no-es --no-support-nonzero-baseinstance --flip-vert-y --fixup-clipspace --output "$O/$n.v.glsl"
  "$SC" "$O/$n.f.spv" --version 330 --no-es --no-support-nonzero-baseinstance --output "$O/$n.f.glsl"
  "$GLSLC" --uniform-mode block -vs "$O/$n.v.glsl" -ps "$O/$n.f.glsl" -o "$O/$n.gsh"
  { echo "/* Generado por build_shaders.sh: no editar. */"
    xxd -i "$O/$n.gsh" | sed -e "s/^unsigned char .*\[\]/static unsigned char ${n}_gsh[] __attribute__((aligned(64)))/" -e 's/^unsigned int .*_len = \(.*\);/static const unsigned int '"${n}"'_gsh_len = \1;/'
  } > ${n}_gsh.h
done
