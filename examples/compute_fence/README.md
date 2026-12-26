# compute_fence

Can the GPU itself wait for a compute dispatch? The technique: an end-of-pipe timestamp (`GX2SubmitUserTimeStamp`) followed by a
command processor wait on it (`GX2SetGPUFence`), with no CPU stall. Raw GX2, no SDL.

A long kernel writes 256 Ki words to the export buffer. Every check has its own control, which must see unfinished output:

| Check | What is done right after the dispatch | Expected |
|---|---|---|
| A (control) | the CPU reads when a `TOP` timestamp appears | unfinished |
| B | the CPU reads when a `BOTTOM_AFTER_FLUSH` timestamp appears | complete |
| C1 (control) | the GPU copies the output (`CP_DMA`), no fence | unfinished |
| C2 | the same with the timestamp and `GX2SetGPUFence` before the copy | complete |

GREEN: B and C2 are complete and both controls fail. YELLOW: complete, but a control saw complete output too (inconclusive).
RED: B or C2 saw unfinished output. Log: `sd:/compute_fence.txt`. If the screens freeze, the GPU hung.

The function signatures are not in the wut headers; they come from the Cemu and decaf-emu reimplementations of GX2.

    ./build_shaders.sh
    ../../tools/wiiu-cmake.sh -S . -B ../../workspace/compute_fence_build && cmake --build ../../workspace/compute_fence_build
