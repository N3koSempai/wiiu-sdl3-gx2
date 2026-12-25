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
printf '#version 450\nlayout(local_size_x=64) in;\nlayout(std430,binding=0) buffer B { uint v[]; };\nvoid main() { v[gl_GlobalInvocationID.x] += 1u; }\n' > $C/rw.comp
if $C/computec $C/rw.comp $C/rw.gsh >/dev/null 2>&1; then echo "FAIL: a read+write buffer must be rejected"; exit 1; fi
echo "ok   read+write buffer rejected"
