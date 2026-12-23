#!/usr/bin/env bash
# Compila el fork 'wiiu' de CafeGLSL (lousyphreak/CafeGLSL), necesario para `wiiu-shaderc --storage`.
# El release oficial rc1 NO acepta storage buffers. Version fijada: commit $COMMIT (probada en consola, ver docs/SHADERS.md).
# Si faltan flex/bison/meson>=1.4 y hay podman o docker, compila dentro de un contenedor Ubuntu 24.04 (sin tocar el sistema).
# Resultado: workspace/cafeglsl-wiiu/repo/build-host/cafecompiler/glslcompiler
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
COMMIT="dcb241d15940a0a5019db89c26edde2cb71ac577"
DIR="$ROOT/workspace/cafeglsl-wiiu"
mkdir -p "$DIR"
[ -d "$DIR/repo/.git" ] || git clone --branch wiiu https://github.com/lousyphreak/CafeGLSL.git "$DIR/repo"
git -C "$DIR/repo" fetch -q origin wiiu 2>/dev/null || true
git -C "$DIR/repo" checkout -q "$COMMIT"

MESON_ARGS=(-Db_sanitize=none -Dtools=glsl -Dvulkan-drivers= -Dgallium-drivers=r600 -Db_lundef=false -Dglx=disabled -Degl=disabled -Dplatforms= -Dllvm=disabled --buildtype=release)
if command -v flex >/dev/null && command -v bison >/dev/null && command -v meson >/dev/null && command -v ninja >/dev/null; then
  cd "$DIR/repo"; rm -rf build-host
  meson setup build-host "${MESON_ARGS[@]}"
  ninja -C build-host cafecompiler/libcafeglsl.a cafecompiler/glslcompiler
else
  ENGINE="$(command -v podman || command -v docker || true)"
  [ -n "$ENGINE" ] || { echo "need flex, bison, meson>=1.4 and ninja, or podman/docker" >&2; exit 1; }
  "$ENGINE" run --rm -v "$DIR:/work" docker.io/library/ubuntu:24.04 bash -c '
    set -e; export DEBIAN_FRONTEND=noninteractive
    apt-get update -qq
    apt-get install -y -qq --no-install-recommends build-essential ca-certificates git pkg-config ninja-build python3-pip python3-setuptools python3-mako python3-yaml python3-packaging bison flex zlib1g-dev libexpat1-dev
    pip3 install -q --break-system-packages "meson>=1.4"
    cd /work/repo && rm -rf build-host
    meson setup build-host '"${MESON_ARGS[*]}"'
    ninja -j8 -C build-host cafecompiler/libcafeglsl.a cafecompiler/glslcompiler'
fi
echo
echo "OK. Usalo asi:"
echo "  export GLSLCOMPILER=$DIR/repo/build-host/cafecompiler/glslcompiler"
echo "  tools/wiiu-shaderc --storage -vs <vert> -fs <frag> -o <out.gsh>"
