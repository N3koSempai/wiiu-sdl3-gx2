# compute_apps

Three apps for compute in the SDL_gpu driver. Each logs to `sd:/<name>.txt`; HOME quits.

| App | What it does | Log |
|---|---|---|
| `compute_stress` | Does the fast sync (`SDL_GPU_GX2_COMPUTE_SYNC=wait`) really wait? With a control without sync that must fail | `compute_stress.txt` |
| `compute_spritebatch` | 8192 sprites built by a kernel every frame; times both sync modes | `compute_sprites.txt` |
| `compute_image` | Kernels writing storage textures: formats, partial write, mip, array layer, `cycle` | `compute_image.txt` |

They need an SDL whose GX2 backend has compute (not in the pinned SDL yet):

```bash
examples/compute_apps/build_shaders.sh
tools/wiiu-cmake.sh -S examples/compute_apps -B workspace/compute_apps_build -DCMAKE_TOOLCHAIN_FILE="$DEVKITPRO/cmake/WiiU.cmake" \
  -DSDL_SRC=<SDL tree> -DSDL_BLD=<its build>
cmake --build workspace/compute_apps_build
```

`src/col_gsh.h` is the color shader of SDL's `test/wiiu/gpu_suite`.
