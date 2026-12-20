#!/usr/bin/env bash
# Mueve las variables globales (.data*/.bss*) de un objeto a secciones propias (sdl3_isod / sdl3_isob), para que el módulo
# pueda guardar su estado inicial y restaurarlo al empezar cada app (SDL espera que su estado estático viva lo que el proceso).
# Además renombra memalign/free a sdl3_app_memalign/sdl3_app_free (src/module/main.c): SOLO SDL y el driver reservan en el heap
# de la app. Un --wrap global también desviaba el memalign/free de wut (devoptab, reent) que usa el propio módulo, y eso bloqueaba
# la salida de las apps (docs/MODULE_INTERNALS.md, lesson 1). Y atexit a sdl3_app_atexit: lista propia que la app ejecuta al terminar.
#   tools/isolate-object.sh <entrada.o> <salida.o>
set -euo pipefail
. "$(dirname "${BASH_SOURCE[0]}")/wiiu-env.sh"
OBJCOPY="$DEVKITPPC/bin/powerpc-eabi-objcopy"; OBJDUMP="$DEVKITPPC/bin/powerpc-eabi-objdump"
args=()
while read -r sec; do
  case "$sec" in
    .data|.data.*) args+=(--rename-section "$sec=sdl3_isod,alloc,load,data,contents");;
    .bss|.bss.*)   args+=(--rename-section "$sec=sdl3_isob,alloc");;
  esac
done < <("$OBJDUMP" -h "$1" | awk 'NR>5 && $2 ~ /^\./ {print $2}')
"$OBJCOPY" "${args[@]}" --redefine-sym memalign=sdl3_app_memalign --redefine-sym free=sdl3_app_free --redefine-sym atexit=sdl3_app_atexit "$1" "$2"
