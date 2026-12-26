# wut_compute_check

Runs the compute declarations and the libgfd compute loader of wut on the console and checks every word the kernels write:
loader errors, uniform blocks and loose uniforms found by name, work groups smaller and larger than 64, 2D and 3D dispatches,
new counts in the same `GX2DispatchParams`, loops, a texture with its sampler, and a program kept in `gx2rBuffer`.

It needs a wut with compute support. All 10 tests pass on a real console (26 Dec 2026). Build it like `examples/wut_compute` (`build_shaders.sh` regenerates the shaders), copy
`wut_compute_check.wuhb` to `sd:/wiiu/apps/` and run it: green or red, details in `sd:/wut_compute_check.txt`. The logs of the
console runs are in `results/`.

A wrong compute setup can hang the GPU: the last line of the log names the dispatch. Hold the power button.
