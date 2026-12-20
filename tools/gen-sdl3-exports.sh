#!/usr/bin/env bash
# Genera la lista de funciones públicas de SDL3 que exporta el módulo: las declaradas en external/SDL/include/SDL3
# que además están definidas en libSDL3.a (compilada para Wii U). Salidas:
#   src/module/exports_list.txt   (una función por línea; es el contrato de la API pública)
#   src/module/exports_gen.c      (WUMS_EXPORT_FUNCTION por cada función; lo compila el módulo)
set -euo pipefail
cd "$(dirname "$0")/.."
. "$(dirname "${BASH_SOURCE[0]}")/wiiu-env.sh"
export LC_ALL=C   # the sort order must not depend on the machine's language: the output is committed and compared by the CI
NM="$DEVKITPPC/bin/powerpc-eabi-nm"; LIB=workspace/sdl_build/libSDL3.a
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
# Declaradas: "SDLCALL SDL_Nombre(" en las cabeceras públicas (algunas declaraciones ocupan varias líneas).
cat external/SDL/include/SDL3/*.h | tr '\n' ' ' | grep -oE 'SDLCALL +SDL_[A-Za-z0-9_]+ *\(' | sed -E 's/.*(SDL_[A-Za-z0-9_]+).*/\1/' | sort -u > "$T/decl"
# Definidas (símbolos de texto globales).
"$NM" -g --defined-only "$LIB" 2>/dev/null | awk '$2=="T"{print $3}' | sort -u > "$T/def"
comm -12 "$T/decl" "$T/def" > src/module/exports_list.txt
comm -23 "$T/decl" "$T/def" > "$T/missing"
{
  echo "/* Generado por tools/gen-sdl3-exports.sh: no editar. */"
  echo "#include <wums.h>"
  while read -r f; do echo "extern void $f(void);"; done < src/module/exports_list.txt
  while read -r f; do echo "WUMS_EXPORT_FUNCTION($f);"; done < src/module/exports_list.txt
} > src/module/exports_gen.c
echo "exportadas: $(wc -l < src/module/exports_list.txt)  declaradas y no definidas en esta plataforma: $(wc -l < "$T/missing")"
