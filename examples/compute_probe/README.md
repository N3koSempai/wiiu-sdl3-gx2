# compute_probe

The smallest possible test of **compute shaders** on the Wii U, without SDL. **T1 and T2 pass on a real console** (25 Dec
2026). Cemu is not a way to check it.

What the console showed:

- Exported words are **little-endian**.
- The shader reads the dispatch counts through the texture cache: invalidate `CPU | TEXTURE` on `GX2DispatchParams` before every
  dispatch, or it keeps the counts of an earlier one from the same address.

| Test | What it does | Expected |
|---|---|---|
| T1 | 4 groups of 64 invocations write `0xC0DE0000 + id` to the shader export buffer | 256 words |
| T2 | 8x4 work groups read a read-only storage buffer and a uniform block and write `in * 3 + 1` | 512 words |

## Build

```sh
tools/wiiu-cmake.sh -S examples/compute_probe -B build-compute_probe
cmake --build build-compute_probe
```

The shaders are pregenerated (`src/*_gsh.h`). To regenerate them: `tools/build-cafeglsl-wiiu.sh`, `tools/wiiu-computec/build.sh`,
then `examples/compute_probe/build_shaders.sh`. The host tests of the compiler and the loader are in `tests/compute`.

## Run

Copy `compute_probe.wuhb` to `sd:/wiiu/apps/`. It runs by itself; the screens turn **green** (both tests passed) or **red**.
The details are in `sd:/compute_probe.txt`, written before each step.

**This can hang the GPU.** If the screen stays black, hold the power button to turn the console off; the last line of the log
names the step that did not return.

## Where the knowledge comes from

- The compiler and its dispatch / resource ABI: the `wiiu` branch of [lousyphreak/CafeGLSL](https://github.com/lousyphreak/CafeGLSL).
- The GX2 compute declarations (`src/compute_gx2.h`): [lousyphreak/wut](https://github.com/lousyphreak/wut) (zlib).
