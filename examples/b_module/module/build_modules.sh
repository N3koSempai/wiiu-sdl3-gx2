#!/usr/bin/env bash
# Genera y compila los módulos de prueba H6: "probeN" exporta N funciones (probe_fn_0..N-1) y 1 dato.
# Salida: b_module/out/probeN.wms  (copiar a sd:/wiiu/environments/aroma/modules/ y reiniciar Aroma)
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
out="$here/../out"; mkdir -p "$out"
. "$(dirname "${BASH_SOURCE[0]}")/../../../tools/wiiu-env.sh" --full
for n in ${@:-500 1500 3000 6000}; do
  d="$here/build_$n"; rm -rf "$d"; mkdir -p "$d/source"
  sed "s/@TARGET@/probe$n/" "$here/Makefile.tpl" > "$d/Makefile"
  {
    echo '#include <wums.h>'
    echo "WUMS_MODULE_EXPORT_NAME(\"homebrew_probe$n\");"
    echo 'WUMS_MODULE_AUTHOR("proyecto-wiiu"); WUMS_MODULE_VERSION("0.1"); WUMS_MODULE_LICENSE("MIT");'
    echo "WUMS_MODULE_DESCRIPTION(\"Prueba H6: $n exports\");"
    echo "int probe_data_value = $n;"
    echo 'WUMS_EXPORT_DATA(probe_data_value);'
    echo 'WUMS_INITIALIZE() {}'
    for ((i=0;i<n;i++)); do
      printf 'int probe_fn_%d(int x) { return x + %d; }\nWUMS_EXPORT_FUNCTION(probe_fn_%d);\n' $i $i $i
    done
  } > "$d/source/main.c"
  make -C "$d" >/dev/null 2>"$d/err.txt" || { echo "FALLO probe$n"; tail -5 "$d/err.txt"; continue; }
  cp "$d/probe$n.wms" "$out/"; ls -l "$out/probe$n.wms" | awk '{print $5, $9}'
done
