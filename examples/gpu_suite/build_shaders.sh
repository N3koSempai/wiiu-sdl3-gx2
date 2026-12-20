#!/usr/bin/env bash
# Shaders de gpu_suite: GLSL 450 (convención SDL_gpu) -> SPIR-V -> GLSL 330 -> .gsh (BLOCK) -> <nombre>_gsh.h
# Los vertex shaders llevan --flip-vert-y --fixup-clipspace (semántica Vulkan que espera SDL_gpu; ver DECISIONES V-7/V-14).
set -euo pipefail
cd "$(dirname "$0")"
GLSLC="${GLSLCOMPILER:-../../external/cafeglsl-release/linux/cafeglsl-1.0.0-rc1-linux-x86_64/bin/glslcompiler}"
SC="${SPIRVCROSS:-$HOME/.local/opt/spirv-cross/usr/bin/spirv-cross}"
O=shaders/out; mkdir -p "$O"
# nombre:vertex:fragment
for entry in ${ONLY:-col:col:col inst:inst:col locs:locs:col tex:tex:tex tex2:tex:tex2 multi:multi:multi mrt:col:mrt arr:tex:arr vol:tex:vol cube:tex:cube cubedir:tex:cubedir}; do
  IFS=: read -r n v f <<<"$entry"
  glslangValidator -V shaders/$v.vert -o "$O/$n.v.spv" >/dev/null
  glslangValidator -V shaders/$f.frag -o "$O/$n.f.spv" >/dev/null
  "$SC" "$O/$n.v.spv" --version 330 --no-es --no-support-nonzero-baseinstance --flip-vert-y --fixup-clipspace --output "$O/$n.v.glsl"
  "$SC" "$O/$n.f.spv" --version 330 --no-es --no-support-nonzero-baseinstance --output "$O/$n.f.glsl"
  echo "== $n"; "$GLSLC" --uniform-mode block -vs "$O/$n.v.glsl" -ps "$O/$n.f.glsl" -o "$O/$n.gsh"
  { echo "/* Generado por build_shaders.sh: no editar. */"
    xxd -i "$O/$n.gsh" | sed -e "s/^unsigned char .*\[\]/static unsigned char ${n}_gsh[] __attribute__((aligned(64)))/" -e 's/^unsigned int .*_len = \(.*\);/static const unsigned int '"${n}"'_gsh_len = \1;/'
  } > ${n}_gsh.h
done
