#!/usr/bin/env bash
# GLSL 450 (convención SDL_gpu) -> SPIR-V -> GLSL 330 -> .gsh (BLOCK) -> <nombre>_gsh.h
# Tabla: nombre:vertex:fragment (sin extensión, en shaders/)
set -euo pipefail
cd "$(dirname "$0")"
GLSLC="${GLSLCOMPILER:-../../external/cafeglsl-release/linux/cafeglsl-1.0.0-rc1-linux-x86_64/bin/glslcompiler}"
SC="${SPIRVCROSS:-$HOME/.local/opt/spirv-cross/usr/bin/spirv-cross}"
O=shaders/out; mkdir -p "$O"
# Banderas de SPIRV-Cross comunes: --no-support-nonzero-baseinstance evita el uniform suelto
# SPIRV_Cross_BaseInstance (CafeGLSL lo lee de un recurso sin rellenar: basura). flat3vk añade las
# banderas de convención Vulkan->GX2: --flip-vert-y y --fixup-clipspace.
for entry in flat:flat:flat tex:tex:tex flat3:flat3:flat multi:multi:multi inst2:inst2:multi stdchk:stdchk:stdchk flat3vk:flat3:flat; do
  IFS=: read -r n v f <<<"$entry"
  XF="--no-support-nonzero-baseinstance"; [ "$n" = flat3vk ] && XF="$XF --flip-vert-y --fixup-clipspace"
  glslangValidator -V shaders/$v.vert -o "$O/$n.v.spv" >/dev/null
  glslangValidator -V shaders/$f.frag -o "$O/$n.f.spv" >/dev/null
  spirv-val "$O/$n.v.spv"; spirv-val "$O/$n.f.spv"
  "$SC" "$O/$n.v.spv" --version 330 --no-es $XF --output "$O/$n.v.glsl"
  "$SC" "$O/$n.f.spv" --version 330 --no-es --output "$O/$n.f.glsl"
  echo "== $n"; "$GLSLC" --uniform-mode block -vs "$O/$n.v.glsl" -ps "$O/$n.f.glsl" -o "$O/$n.gsh"
  {
    echo "/* Generado por common/build_shaders.sh: no editar. */"
    xxd -i "$O/$n.gsh" | sed -e "s/^unsigned char .*\[\]/static unsigned char ${n}_gsh[] __attribute__((aligned(64)))/" -e '/_len = /d'
  } > ${n}_gsh.h
done
