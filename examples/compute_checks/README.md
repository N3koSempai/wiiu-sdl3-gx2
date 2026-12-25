# compute_checks

Seven independent checks of what a compute driver for `SDL_gpu` would need from the console. Follows
[`../compute_probe`](../compute_probe), which showed that a dispatch runs. **Hardware only.**

| # | Check |
|---|---|
| 1 | Drawing still works after a dispatch |
| 2 | Drawing with vertices written by compute |
| 3 | Several writable buffers in the one export region |
| 4 | A kernel reads the output of another |
| 5 | A kernel reads a texture |
| 6 | A kernel writes an image, which is copied to a tiled texture |
| 7 | Shared memory and a barrier inside a 64-lane group |

**Result on a real console (25 Dec 2026): 2 to 7 pass, 1 fails.** Check 1 fails by design of its question: after a dispatch,
restoring the shader mode and the context state is **not** enough (the draw does nothing); binding the whole graphics state again
works. A driver must emit its state again after compute.

One bar per check, from the top: green pass, red fail, yellow skipped. The details are in `sd:/compute_checks.txt`.
If the console hangs, turn it off (hold the power button) and open the app again: it skips the check that hung.

```sh
tools/wiiu-cmake.sh -S examples/compute_checks -B build-compute_checks
cmake --build build-compute_checks
```

The shaders are pregenerated (`src/shaders_gsh.h`); `build_shaders.sh` regenerates them.
