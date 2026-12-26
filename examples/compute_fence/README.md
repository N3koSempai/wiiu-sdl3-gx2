# compute_fence

What makes the GPU wait for a compute dispatch before it copies the output? Raw GX2, no SDL. A long kernel writes 256 Ki words to
the export buffer; right after the dispatch the command processor copies them (`CP_DMA`), with one of these in between:

nothing (control), leaving compute mode (what the driver does), `WAIT_UNTIL`, `PS_PARTIAL_FLUSH`, an end-of-pipe timestamp plus
`GX2SetGPUFence` (with `BOTTOM` and with `BOTTOM_AFTER_FLUSH`), and `CS_PARTIAL_FLUSH` (last: it may hang).

For each, the log says how much of the copy was missing and whether the source was only late or the data was lost. It first
measures how long a dispatch takes and checks that the timestamps arrive. GREEN: something waits and the control fails.
YELLOW: something was complete, but the control too. RED: nothing waited. Log: `sd:/compute_fence.txt`.

The first run of an earlier version on the console: a `TOP` timestamp appears while the kernel is still running, and after a
`BOTTOM_AFTER_FLUSH` timestamp 3/4 of the output was still missing even after `GX2DrawDone`.

The `GX2SubmitUserTimeStamp` and `GX2SetGPUFence` signatures are not in the wut headers; they come from the Cemu and decaf-emu
reimplementations of GX2.

    ./build_shaders.sh
    ../../tools/wiiu-cmake.sh -S . -B ../../workspace/compute_fence_build && cmake --build ../../workspace/compute_fence_build
