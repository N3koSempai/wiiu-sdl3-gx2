#!/usr/bin/env bash
# Pruebas automáticas de tools/wiiu-shaderc: los pares de ok/ deben compilar; los de fail/ deben fallar con el mensaje esperado.
cd "$(dirname "$0")" || exit 1
SC=../../tools/wiiu-shaderc; OUT="$(mktemp -d)"; trap 'rm -rf "$OUT"' EXIT
pass=0; bad=0
ok_case()   { # nombre vs fs
  if $SC -q -vs "$2" -fs "$3" -o "$OUT/$1.gsh" 2>"$OUT/err" && [ -s "$OUT/$1.gsh" ]; then echo "OK    $1"; pass=$((pass+1))
  else echo "MAL   $1 (debía compilar): $(head -c 300 "$OUT/err")"; bad=$((bad+1)); fi
}
fail_case() { # nombre vs fs codigo_esperado texto_esperado
  $SC -q -vs "$2" -fs "$3" -o "$OUT/$1.gsh" 2>"$OUT/err"; rc=$?
  if [ "$rc" = "$4" ] && grep -q -- "$5" "$OUT/err" && [ ! -e "$OUT/$1.gsh" ]; then echo "OK    $1 (falla como se espera: $5)"; pass=$((pass+1))
  else echo "MAL   $1 (rc=$rc, esperado $4 con '$5'): $(head -c 300 "$OUT/err")"; bad=$((bad+1)); fi
}
ok_case glsl_basico   ok/basic.vert ok/basic.frag
ok_case glsl_textura  ok/tex.vert   ok/tex.frag
ok_case hlsl_quad     ok/texquad.vert.hlsl ok/texquad.frag.hlsl
fail_case ssbo     fail/v_ok.vert fail/ssbo.frag    2 "storage buffers"
fail_case storimg  fail/v_ok.vert fail/storimg.frag 2 "imágenes de almacenamiento"
fail_case f64      fail/v_ok.vert fail/f64.frag     2 "64 bits"
fail_case compute  fail/v_ok.vert fail/comp.comp    2 "compute"
fail_case geometry fail/geo.geom   ok/basic.frag    2 "geometry"
fail_case sintaxis fail/v_ok.vert fail/syntax.frag  3 "glslang no pudo compilar"
fail_case noexiste fail/v_ok.vert fail/nada.frag    1 "no existe"
echo "Resultado: $pass bien, $bad mal"
[ "$bad" = 0 ]
