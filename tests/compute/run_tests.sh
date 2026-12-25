#!/usr/bin/env bash
# Host tests of the compute tools: computec and the compute .gsh loader. Needs tools/wiiu-computec/build.sh run once.
set -euo pipefail
cd "$(dirname "$0")/../.."
C=workspace/wiiu-computec
[ -x $C/computec ] || { echo "run tools/wiiu-computec/build.sh first" >&2; exit 1; }
gcc -Wall -Wextra -Werror -g -fsanitize=address,undefined -Iexamples/compute_probe/src tests/compute/loader_test.c \
    examples/compute_probe/src/compute_gsh.c -o $C/loader_test
for s in ids scale diag; do $C/computec examples/compute_probe/shaders/$s.comp $C/$s.gsh >/dev/null; done
$C/loader_test $C/ids.gsh 64 1 0
$C/loader_test $C/scale.gsh 8 4 1
$C/loader_test $C/diag.gsh 64 1 0
for s in "fill 64 1" "quad 64 1" "multi 8 8" "chain 64 1" "texread 8 8" "image 8 8" "shared 64 1" "copy 64 1" "partial 64 1"; do
    set -- $s
    $C/computec examples/compute_checks/shaders/$1.comp $C/$1.gsh >/dev/null
    $C/loader_test $C/$1.gsh $2 $3 0   # no shader may need a uniform block the app does not upload
done
printf '#version 450\nlayout(local_size_x=64) in;\nlayout(std430,binding=0) buffer B { uint v[]; };\nvoid main() { v[gl_GlobalInvocationID.x] += 1u; }\n' > $C/rw.comp
if $C/computec $C/rw.comp $C/rw.gsh >/dev/null 2>&1; then echo "FAIL: a read+write buffer must be rejected"; exit 1; fi
echo "ok   read+write buffer rejected"
