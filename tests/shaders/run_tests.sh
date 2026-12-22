#!/usr/bin/env bash
# Automatic tests of tools/wiiu-shaderc: the pairs in ok/ must compile; the ones in fail/ must fail with the expected message and exit code.
cd "$(dirname "$0")" || exit 1
SC=../../tools/wiiu-shaderc; OUT="$(mktemp -d)"; trap 'rm -rf "$OUT"' EXIT
pass=0; bad=0
ok_case()   { # name vs fs
  if $SC -q -vs "$2" -fs "$3" -o "$OUT/$1.gsh" 2>"$OUT/err" && [ -s "$OUT/$1.gsh" ]; then echo "OK    $1"; pass=$((pass+1))
  else echo "MAL   $1 (should have compiled): $(head -c 300 "$OUT/err")"; bad=$((bad+1)); fi
}
fail_case() { # name vs fs codigo_esperado texto_esperado
  $SC -q -vs "$2" -fs "$3" -o "$OUT/$1.gsh" 2>"$OUT/err"; rc=$?
  if [ "$rc" = "$4" ] && grep -q -- "$5" "$OUT/err" && [ ! -e "$OUT/$1.gsh" ]; then echo "OK    $1 (fails as expected: $5)"; pass=$((pass+1))
  else echo "MAL   $1 (rc=$rc, expected $4 with '$5'): $(head -c 300 "$OUT/err")"; bad=$((bad+1)); fi
}
ok_case glsl_basico   ok/basic.vert ok/basic.frag
ok_case glsl_textura  ok/tex.vert   ok/tex.frag
ok_case gl330         ok/gl330.vert ok/gl330.frag
ok_case gles100       ok/gles100.vert ok/gles100.frag
ok_case hlsl_quad     ok/texquad.vert.hlsl ok/texquad.frag.hlsl
fail_case ssbo     fail/v_ok.vert fail/ssbo.frag    2 "storage buffers"
fail_case storimg  fail/v_ok.vert fail/storimg.frag 2 "storage images"
fail_case f64      fail/v_ok.vert fail/f64.frag     2 "64-bit"
fail_case gl_layout fail/gl330_vert.vert fail/gl_layout.frag 3 "layout"
fail_case compute  fail/v_ok.vert fail/comp.comp    2 "compute"
fail_case geometry fail/geo.geom   ok/basic.frag    2 "geometry"
fail_case sintaxis fail/v_ok.vert fail/syntax.frag  3 "glslang could not compile"
fail_case noexiste fail/v_ok.vert fail/nada.frag    1 "does not exist"
echo "Result: $pass passed, $bad failed"
[ "$bad" = 0 ]
