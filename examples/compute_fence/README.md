# compute_fence

Compute on the console: what a dispatch needs before and after it. Raw GX2, no SDL. A long kernel writes 256 Ki words to the
export buffer.

1. **Entering compute after drawing.** A frame is drawn and then, before the dispatch: nothing (control), the app's own context
   state, `WAIT_UNTIL`, `PS_PARTIAL_FLUSH` or `GX2DrawDone`.
2. **Copying the output** (`CP_DMA`), from an idle GPU: with nothing in between, with the export buffer invalidate, and with an
   end-of-pipe fence (`GX2SubmitUserTimeStamp` + `GX2SetGPUFence`) plus the invalidate.

GREEN: something fixes part 1 and the control loses data. YELLOW: fixed, but the control lost nothing. RED: nothing fixes it.
Log: `sd:/compute_fence.txt`.

Earlier runs on the console: the first dispatch after a drawn frame lost 3/4 of its output (still missing 500 ms later), with
every way of waiting after the dispatch; later dispatches were complete, also with nothing but the invalidate before the copy.
`CS_PARTIAL_FLUSH` broke the following dispatches. A `TOP` timestamp appears while the kernel is still running.

The `GX2SubmitUserTimeStamp` and `GX2SetGPUFence` signatures are not in the wut headers; they come from the Cemu and decaf-emu
reimplementations of GX2.

    ./build_shaders.sh
    ../../tools/wiiu-cmake.sh -S . -B ../../workspace/compute_fence_build && cmake --build ../../workspace/compute_fence_build
