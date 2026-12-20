#!/usr/bin/env bash
# Run make with the full Wii U cross environment, without polluting your shell:
#   tools/wiiu-make.sh            # same as: . tools/wiiu-env.sh --full && make
#   tools/wiiu-make.sh -C src/gpu
set -euo pipefail
. "$HOME/devkitpro/wiiu-cross-shell.sh"
exec make "$@"
