#!/usr/bin/env bash
# The whole build and every check that does not need a console, in the order the documentation describes.
# GitHub Actions runs exactly this (.github/workflows/build.yml), and you can run it yourself:
#
#   tools/ci-build.sh
#
# What it does NOT prove: that anything runs on a Wii U. A green build means "it compiles, links, and the static checks pass";
# every "verified on hardware" statement in the documentation still needs a person with a console.
#
# Needs: a devkitPro installation (devkitPPC, wut), cmake, git, curl, xz. For the shader tests: glslang-tools and spirv-cross.
# WUMS is installed into $DEVKITPRO/wums only when it is missing, or when CI=true (a throwaway container).
set -euo pipefail
cd "$(dirname "$0")/.."
. tools/wiiu-env.sh
OUT=workspace/ci-artifacts
step() { printf '\n==> %s\n' "$*"; }
die()  { printf '\nFAILED: %s\n' "$*" >&2; exit 1; }

step "1/9 third-party sources (pinned versions)"
tools/fetch-externals.sh

step "2/9 WUMS"
if [ "${CI:-}" = "true" ] || [ ! -f "$DEVKITPRO/wums/lib/libwums.a" ]; then
  tools/install-wums.sh
else
  echo "already installed in $DEVKITPRO/wums: left alone"
fi

step "3/9 SDL for the Wii U"
tools/build-sdl.sh

step "4/9 the list of exported functions is up to date"
LC_ALL=C tools/gen-sdl3-exports.sh
if git rev-parse --git-dir >/dev/null 2>&1; then
  git diff --quiet -- src/module/exports_list.txt src/module/exports_gen.c \
    || die "src/module/exports_list.txt / exports_gen.c are out of date: run LC_ALL=C tools/gen-sdl3-exports.sh and commit the result"
  echo "up to date"
fi

step "5/9 static package"
tools/build-portlib.sh
# (count, do not use `grep -q`: its early exit would SIGPIPE `strings` and, under pipefail, make a real leak look like "no match")
[ "$(strings -a workspace/portlib/stage/opt/devkitpro/portlibs/wiiu/lib/libSDL3.a | grep -cE "$HOME|/home/[a-z]" || true)" = 0 ] \
  || die "the static package contains a local path"

step "6/9 module and import library"
tools/isolate-sdl.sh
tools/wiiu-make.sh -C src/module
tools/check-module-wraps.sh
[ "$("$DEVKITPPC/bin/powerpc-eabi-nm" src/module/sdl3.elf | grep -c __wrap_)" = 0 ] || die "the module has diagnostic --wrap symbols (built with DIAG=1?)"
tools/gen-sdl3-import.sh

step "7/9 test apps (through the module, and with SDL built in)"
tools/wiiu-cmake.sh -S examples/sdl3_module_tests -B workspace/ci/module_tests >/dev/null
tools/wiiu-cmake.sh --build workspace/ci/module_tests -j"$(nproc)"
PREFIX="$PWD/workspace/portlib/stage/opt/devkitpro/portlibs/wiiu"
for mode in static module; do
  extra=()
  [ "$mode" = module ] && extra=(-DUSE_SDL3_MODULE=ON "-DSDL3_MODULE_LIB=$PWD/workspace/sdl3_import/libSDL3_module.a")
  tools/wiiu-cmake.sh -S examples/portlib_test -B "workspace/ci/portlib_$mode" -DCMAKE_PREFIX_PATH="$PREFIX" \
      -DCMAKE_FIND_ROOT_PATH="$PREFIX;$DEVKITPRO/portlibs/wiiu;$DEVKITPRO/wut" "${extra[@]}" >/dev/null
  tools/wiiu-cmake.sh --build "workspace/ci/portlib_$mode" -j"$(nproc)"
done

step "8/9 shader tool tests"
if command -v glslangValidator >/dev/null && { command -v spirv-cross >/dev/null || [ -n "${SPIRVCROSS:-}" ]; }; then
  bash tests/shaders/run_tests.sh
else
  echo "skipped: glslangValidator and spirv-cross are not installed"
fi

step "9/9 collect the results"
rm -rf "$OUT"; mkdir -p "$OUT"
cp workspace/portlib/wiiu-sdl3-gx2-*.tar.gz src/module/sdl3.wms workspace/sdl3_import/libSDL3_module.a "$OUT/"
cp -r licenses "$OUT/licenses"
# Which commit these products come from (tools/package-release.sh refuses products that do not match the commit being released)
{ git rev-parse HEAD; [ -z "$(git status --porcelain)" ] && echo clean || echo dirty; } > "$OUT/BUILT_FROM" 2>/dev/null || echo unknown > "$OUT/BUILT_FROM"
cat > "$OUT/README.txt" <<EOF
Built by tools/ci-build.sh. This is a CONTINUOUS-INTEGRATION build: it compiles and passes the static checks, but it has NOT been run on a
Wii U. Do not treat it as a release. Releases are made from a build that was tested on a console (see CONTRIBUTING.md).
sdl3.wms is conveyed under the GPL-3.0-or-later: see licenses/sdl3.wms-NOTICE.txt.
EOF
ls -la "$OUT" | sed 's/^/  /'
echo
echo "OK: everything built and every static check passed."
