#!/usr/bin/env bash
# Genera la librería de importación del módulo SDL3: workspace/sdl3_import/libSDL3_module.a
# (un objeto por función, así el enlazador solo incluye las que la app usa). Lee src/module/exports_list.txt.
set -euo pipefail
cd "$(dirname "$0")/.."
. "$(dirname "${BASH_SOURCE[0]}")/wiiu-env.sh"
OUT=workspace/sdl3_import; rm -rf "$OUT"; mkdir -p "$OUT/s" "$OUT/o"
CC=$DEVKITPPC/bin/powerpc-eabi-gcc; AR=$DEVKITPPC/bin/powerpc-eabi-ar
while read -r f; do
cat > "$OUT/s/$f.s" <<EOS
	.section .text.$f,"ax",@progbits
	.globl $f
	.type $f,@function
$f:
	lis 11,p_$f@ha
	lwz 11,p_$f@l(11)
	mtctr 11
	bctr
	.size $f,.-$f
u_$f:
	lis 11,p_$f@ha
	addi 11,11,p_$f@l
	lis 12,n_$f@ha
	addi 12,12,n_$f@l
	b sdl3_import_lazy
	.section .rodata.n_$f,"a",@progbits
n_$f:	.asciz "$f"
	.section .data.p_$f,"aw",@progbits
	.balign 4
p_$f:	.long u_$f
	.section sdl3_imports,"aw",@progbits
	.long n_$f, p_$f, sdl3_import_anchor
EOS
done < src/module/exports_list.txt
ls "$OUT/s" | sed 's/\.s$//' | xargs -P"$(nproc)" -I{} "$CC" -c "$OUT/s/{}.s" -o "$OUT/o/{}.o"
"$CC" -O2 -mcpu=750 -c src/module/import/resolver.c -I"$DEVKITPRO/wut/include" -D__WIIU__ -D__WUT__ -o "$OUT/resolver.o"
"$CC" -c src/module/import/lazy.S -o "$OUT/lazy.o"
rm -f "$OUT/libSDL3_module.a"; "$AR" rcs "$OUT/libSDL3_module.a" "$OUT"/o/*.o "$OUT/resolver.o" "$OUT/lazy.o"
ls -l "$OUT/libSDL3_module.a"
