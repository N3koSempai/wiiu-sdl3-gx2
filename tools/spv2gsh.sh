#!/usr/bin/env bash
# Converts pairs of SPIR-V shaders (the precompiled ones of SDL_gpu_examples) into CafeGLSL .gsh files, one per vertex+fragment pair.
#   tools/spv2gsh.sh <pairs.txt> <spirv_dir> <output_dir> <report.txt>
# Pipeline: SPIR-V -> SPIRV-Cross (GLSL 330; the vertex shader with --flip-vert-y --fixup-clipspace) -> glslcompiler --uniform-mode block -> .gsh
set -uo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
PAIRS="$1"; SPV="$2"; OUT="$3"; REP="$4"
GLSLC="${GLSLCOMPILER:-$ROOT/external/cafeglsl-release/linux/cafeglsl-1.0.0-rc1-linux-x86_64/bin/glslcompiler}"
SC="${SPIRVCROSS:-$(command -v spirv-cross || echo "$HOME/.local/opt/spirv-cross/usr/bin/spirv-cross")}"   # env var, then PATH
mkdir -p "$OUT"; TMP="$(mktemp -d)"; : > "$REP"
declare -A seen
while read -r ex vs fs; do
  [[ -z "$ex" || "$ex" == \#* ]] && continue
  key="$vs+$fs"
  [[ -n "${seen[$key]:-}" ]] && continue
  seen[$key]=1
  if ! "$SC" "$SPV/$vs.spv" --version 330 --no-es --no-support-nonzero-baseinstance --flip-vert-y --fixup-clipspace --output "$TMP/v.glsl" 2>"$TMP/e1" \
     || ! "$SC" "$SPV/$fs.spv" --version 330 --no-es --no-support-nonzero-baseinstance --output "$TMP/f.glsl" 2>>"$TMP/e1"; then
    echo "FAILED spirv-cross  $key: $(head -c 200 "$TMP/e1" | tr '\n' ' ')" >> "$REP"; continue
  fi
  if "$GLSLC" --uniform-mode block -vs "$TMP/v.glsl" -ps "$TMP/f.glsl" -o "$OUT/$key.gsh" >"$TMP/e2" 2>&1 && [ -s "$OUT/$key.gsh" ]; then
    echo "OK    $key" >> "$REP"
  else
    echo "FAILED glslcompiler $key: $(grep -v '^GX2_SHADER_MODE' "$TMP/e2" | head -c 300 | tr '\n' ' ')" >> "$REP"
    rm -f "$OUT/$key.gsh"
  fi
done < "$PAIRS"
rm -rf "$TMP"
cat "$REP"
