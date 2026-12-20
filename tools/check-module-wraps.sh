#!/usr/bin/env bash
# Safety check for module builds that use `-Wl,--wrap=<symbol>` (make DIAG=1).
# A wrapped symbol must be a FUNCTION. If it is a variable (type D/B/R/G/V in nm: e.g. MEMAllocFromDefaultHeapEx in wut is a
# function-pointer variable), every read of it loads code as if it were a pointer and the module crashes at boot, which leaves
# the console on a black screen when Aroma starts. Exit code 1 = do NOT copy this module to the SD.
#   tools/check-module-wraps.sh [src/module/sdl3.elf] [src/module/Makefile]
set -euo pipefail
cd "$(dirname "$0")/.."
. "$(dirname "${BASH_SOURCE[0]}")/wiiu-env.sh"
ELF=${1:-src/module/sdl3.elf}; MK=${2:-src/module/Makefile}
NM="$DEVKITPPC/bin/powerpc-eabi-nm"
bad=0; n=0
for sym in $(grep -o -- '--wrap=[A-Za-z0-9_]*' "$MK" | sed 's/--wrap=//' | sort -u); do
  n=$((n+1))
  # type of the real symbol; lower/upper case both count (t/T function, d/D/b/B/r/R/g/G/v/V data)
  t=$($NM "$ELF" | awk -v s="$sym" '$3==s && !seen {print $2; seen=1}')   # no early exit: it would SIGPIPE nm under pipefail
  case "$t" in
    T|t|W|w|U|u|"") ;;                       # function (or an import stub / not linked in)
    *) echo "BAD: --wrap=$sym but '$sym' is DATA (nm type '$t') in $ELF"; bad=1 ;;
  esac
done
[ $bad -eq 0 ] && echo "check-module-wraps: $n wrapped symbols, all functions: OK" || { echo "check-module-wraps: FAILED"; exit 1; }
