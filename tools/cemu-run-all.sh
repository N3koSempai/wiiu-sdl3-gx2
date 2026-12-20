#!/usr/bin/env bash
# Corre pruebas en Cemu (Xvfb aislado) y deja capturas en workspace/cemu/out/.
#   tools/cemu-run-all.sh            -> todas
#   tools/cemu-run-all.sh h0_state   -> solo las nombradas
set -uo pipefail
cd "$(dirname "$0")/.."
OUT=workspace/cemu/out
run() { # nombre ruta wait n step
  local n=$1 f=$2; local w=${3:-12} c=${4:-2} st=${5:-4}
  [ -f "$f" ] || { echo "falta $f"; return; }
  echo "== $n"; timeout 240 tools/cemu-run.sh "$f" "$w" "$OUT/$n" "$c" "$st" || echo "fallo $n"
}
declare -A PATHS=(
  [h1_spirv]=examples/h1_spirv/build/h1_spirv.wuhb
  [h1_spirv_nomode]=examples/h1_spirv/build_nomode/h1_spirv.wuhb
  [h0_texture]=examples/h0_texture/build/h0_texture.wuhb
  [h0_mem1_a]=examples/h0_mem1/build/h0_mem1_a.wuhb
  [h0_mem1_b]=examples/h0_mem1/build/h0_mem1_b.wuhb
  [h0_mem1_c]=examples/h0_mem1/build/h0_mem1_c.wuhb
  [h0_mem1_d]=examples/h0_mem1/build/h0_mem1_d.wuhb
  [h0_state]=examples/h0_state/build/h0_state.wuhb
  [h0_draw]=examples/h0_draw/build/h0_draw.wuhb
  [h0_std140]=examples/h0_std140/build/h0_std140.wuhb
  [h0_texfmt]=examples/h0_texfmt/build/h0_texfmt.wuhb
  [h0_bench]=examples/h0_bench/build/h0_bench.wuhb
)
ORDER=(h1_spirv h1_spirv_nomode h0_texture h0_mem1_a h0_mem1_b h0_mem1_c h0_mem1_d h0_state h0_draw h0_std140 h0_texfmt h0_bench)
SEL=("${@:-${ORDER[@]}}")
for n in "${SEL[@]}"; do
  if [ "$n" = h0_bench ]; then run "$n" "${PATHS[$n]}" 15 4 25; else run "$n" "${PATHS[$n]}" 12 2 4; fi
done
echo TODAS-LISTAS
