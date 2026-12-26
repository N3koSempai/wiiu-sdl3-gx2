# wut_compute

The smallest compute sample that needs only wut: it loads a `.gsh` with libgfd (`GFDGetComputeShader`), dispatches 4 groups
of 64 invocations and reads the shader export buffer back. No SDL.

It needs a wut with the compute declarations and the compute loader of libgfd; released versions do not have them yet.

## Build

Install that wut, then:

```sh
/opt/devkitpro/portlibs/wiiu/bin/powerpc-eabi-cmake -S . -B build
cmake --build build
```

The shader is pregenerated (`src/fill_gsh.h`). `build_shaders.sh` regenerates it with the compiler of this repository
(`tools/build-cafeglsl-wiiu.sh` and `tools/wiiu-computec/build.sh`).

## Run

Copy `wut_compute.wuhb` to `sd:/wiiu/apps/`. The screens turn **green** if the 256 words are right and **red** otherwise; the
count is in `sd:/wut_compute.txt`. Cemu does not execute compute. A wrong compute setup can hang the GPU: hold the power button.
