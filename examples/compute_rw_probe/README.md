# compute_rw_probe

Can a kernel **read what it writes** in the same dispatch? Without SDL.

**Yes, with acknowledged writes** (console, 26 Dec 2026, 20 dispatches each): all four kernels pass with `WRITE_ACK` +
`WAIT_ACK`. With ordering only, `copy` and `inplace` pass but `back` (96 of 2048 words stale) and `chain` (9 instead of 16)
fail in every run. Only scalar 32-bit words, work groups of 64 and each invocation's own words were tried.

The R700 ISA (7.2) says that a kernel that writes a buffer and reads it back must read it uncached (`READ_MEM`). CafeGLSL can
emit that instruction but rejects these kernels; `rw-probe.patch` (a probe, not a feature: scalar 32-bit loads only, switched
on by the `CAFE_RW_PROBE` variable) lets it through. `1` only keeps the read after the write; `2` also asks for an
acknowledged write and waits for it (`WAIT_ACK`).

Build: `tools/wiiu-cmake.sh -S examples/compute_rw_probe -B workspace/compute_rw_build && cmake --build workspace/compute_rw_build`.
Run `compute_rw_probe.wuhb`; the results are in `sd:/compute_rw.txt`. **This can hang the GPU**: hold the power button.
