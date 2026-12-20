#!/usr/bin/env bash
# Descarga SDL_gpu_examples (zlib, Caleb Cornett) en external/ y prepara la carpeta de contenido para la Wii U:
#   workspace/sd/gpu_examples/Content/{Images,Shaders/Compiled/GSH}   (copiar a sd:/wiiu/apps/gpu_examples/)
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
"$ROOT/tools/fetch-externals.sh" --examples      # SDL_gpu_examples at the commit this project was tested with
cd "$ROOT"
OUT="${1:-$ROOT/workspace/examples_content}"
mkdir -p "$OUT/Content"
rm -rf "$OUT/Content/Images"; cp -r external/SDL_gpu_examples/Content/Images "$OUT/Content/"
tools/spv2gsh.sh examples/gpu_examples/pairs.txt external/SDL_gpu_examples/Content/Shaders/Compiled/SPIRV \
  "$OUT/Content/Shaders/Compiled/GSH" "$OUT/shader_report.txt"
echo "contenido en $OUT"
