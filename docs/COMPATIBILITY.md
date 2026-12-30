# Compatibility, limits and what is not implemented

> Built with supervised AI and manual testing on a real Wii U. See the [README](../README.md#sdl3-for-the-wii-u-on-top-of-gx2).

What works, what does not, and why. Every ✔ below was **run on a physical Wii U** by a person unless the line says otherwise.
Tested on **one console**: a Wii U Retail (WUP-001, 2 GiB of DDR3, system version 5.5.6 USA) running **Aroma beta-26** with Environment Loader 0.3.2, with SDL 3.4.19, module 1.0.0 and the apps in `examples/`.
The Aroma version was identified from its files: all 13 official modules on the SD card were built on 19 April 2026, the date of the beta-26 release.

| Mark | Meaning |
|---|---|
| ✔ | Verified on a real console |
| ◐ | Works, with a caveat you should read |
| ✘ | Not possible: the console's hardware or system software has no such feature |
| ○ | Not implemented yet (it could be; see [section 5](#5-advanced-whats-not-implemented-and-what-could-be-done)) |
| ? | Not tested yet |

---

## 1. Summary

| Area | Status |
|---|---|
| Window, TV and GamePad output | ✔ (a window is on the TV by default; see the window-target note) |
| SDL 2D renderer (`SDL_Renderer`) | ✔ (the port's own `GX2` renderer; since 1.0.3 SDL's `gpu` renderer, on SDL_gpu, can also be selected with `SDL_HINT_RENDER_DRIVER`) |
| SDL_gpu: textures, 3D, depth/stencil, instancing, render targets, mipmaps, blits | ✔ |
| SDL_gpu: up to four color targets at once; one and two channel color targets; float targets with values above 1.0 (HDR rendering, `RGBA16F`, `RGBA32F`, `R11G11B10`) | ✔ (since 1.0.4; `A8` and `B5G6R5` cannot be render targets) |
| SDL_gpu: read-only storage buffers and textures (vertex and fragment) | ✔ (since 1.0.3; hardware only, not in Cemu; shaders that read a storage buffer need the CafeGLSL `wiiu` fork, see `docs/SHADERS.md`) |
| SDL_gpu: compute, writable storage, indirect draw and dispatch | ◐ (since 1.0.3; hardware only; [limits](#compute); tested with SDL linked statically and through the module) |
| SDL_gpu: MSAA (2x, 4x, 8x) for color and depth targets, with resolve; not for integer formats | ✔ (in `main`, not in a release yet) |
| Shaders | ◐ only precompiled `.gsh`, made with `wiiu-shaderc` |
| Threads, mutexes, semaphores, timers | ✔ |
| Files on the SD card | ✔ |
| Audio output | ✔ |
| GamePad buttons, sticks, D-pad, rumble, touch | ✔ (touch: see the window-target note) |
| USB keyboard / mouse | ? |
| Network, system keyboard, main-callbacks mode, other controllers | ? |
| OpenGL, OpenGL ES, Vulkan | ✘ (no backend exists) |

---

## 2. SDL subsystems

Test: `examples/sdl3_module_tests/src/m5_subsystems.c`, run once with SDL linked statically and once through the module.
Results were the same both ways.

| Subsystem | | Details |
|---|---|---|
| Threads (`SDL_CreateThread`, `SDL_WaitThread`) | ✔ | 3 threads, return values correct |
| Mutexes, atomics, semaphores | ✔ | 3 threads × 2000 increments, exact |
| Timing | ✔ | `SDL_Delay(100)` takes 100 ms; performance counter agrees |
| Files on the SD card | ✔ | write, read back, seek, `SDL_GetPathInfo`, `SDL_EnumerateDirectory`, `SDL_RemovePath` (64 KiB) |
| Paths | ✔ | `SDL_GetBasePath()` = `fs:/vol/external01/`; **relative paths work** |
| Audio output | ✔ | AX at 48 kHz, stereo; the device consumed what was queued; 0 underruns in the test |
| GamePad: buttons, two sticks, D-pad | ✔ | one "Wii U Controller 1": 17 buttons, 4 axes, 1 hat; SDL's gamepad mapping applies |
| GamePad rumble | ✔ | `SDL_RumbleJoystick` vibrates the GamePad |
| GamePad touch screen | ◐ | works **only if the window is shown on the GamePad** (next section) |
| System info | ✔ | `SDL_GetSystemRAM()` reports 921 MiB; 3 CPU cores |
| USB keyboard and mouse | ? | the code starts and stops cleanly; no device was connected during the test |
| Network (sockets) | ? | |
| System software keyboard (`SDL_StartTextInput`) | ? | the Wii U port implements it; not run |
| `SDL_MAIN_USE_CALLBACKS` (main callbacks) | ? | exported; not run |
| Several controllers (Pro Controller, Wii Remote…) | ? | |
| Audio recording | ✘ | a non-goal of the port |
| Reading files bundled inside the `.wuhb` | ? | keep data files on the SD card for now |
| SDL3_image / SDL3_ttf / SDL3_mixer | ✘ | no Wii U builds exist; build them yourself as static libraries |

### The window target (TV / GamePad)

A normal window is shown on the **TV only**, and **the GamePad's touch screen only reaches a window shown on the GamePad**. Choose
the screen before creating the window:

```c
SDL_SetHint("SDL_WIIU_WINDOW_TARGET", "both");    /* "tv" (default) | "gamepad" | "both" */
```

or per window with the creation property `"SDL.window.create.wiiu.target"`. Both names live in an **internal header of the Wii U port**,
not in `SDL3/SDL_hints.h`; write them as strings. Two windows at most (see below).

---

## 3. SDL_gpu

SDL's GPU API runs on the GX2 backend that ships in SDL's `wut-port` branch (`src/gpu/gx2`), named `"gx2"`. Create the device with `SDL_GPU_SHADERFORMAT_PRIVATE`. The
backend is chosen whenever SDL's video driver is the Wii U one.

### What works

Verified by a 68-test suite that reads its own render targets back (`examples/gpu_suite`: 61 passed on the first console run; the 7 failures
were wrong expectations in the tests and a few driver details, fixed, and the re-run of those passes) and by the public
`SDL_gpu_examples` (section 7).

| Feature | |
|---|---|
| Graphics pipelines, vertex/index buffers, instancing, indexed draws | ✔ |
| Uniform data (`SDL_PushGPU*UniformData`), including before binding the pipeline | ✔ |
| Samplers and textures: 2D, 2D array, 3D, cube | ✔ |
| Render passes, load/store ops, MRT, depth and stencil, blend, cull, viewport, scissor | ✔ |
| Mipmap generation, blits (including from array / 3D / cube sources, flips, scaling) | ✔ |
| Copy passes, uploads and downloads (including partial regions and row pitch), buffer and texture copies | ✔ |
| Render targets read back to the CPU | ✔ |
| Dynamic buffers rewritten every frame (`cycle = true`) | ✔ |
| Two windows (TV and GamePad) | ✔ (the second goes to the other screen) |

### Texture formats

| Supported | Not supported |
|---|---|
| 8-bit, 16-bit and 32-bit normalized, float, signed/unsigned integer formats of 1, 2 and 4 channels (as in the SDL enum); `A8`; `B5G6R5`; 8-bit sRGB; **BC1, BC2, BC3** (+ sRGB), **BC4, BC5**; depth `D16`, `D24`, `D24S8`, `D32F`, `D32F+S8` | **BC6H, BC7, ASTC** (the GPU has none); cubemap **arrays**; any format not in the left column returns `SDL_gpu/GX2: texture format not supported` |

### Limits

| Limit | Value / behaviour |
|---|---|
| Windows | 2 (TV and GamePad) |
| Present modes | VSYNC and IMMEDIATE only |
| Swapchain composition | SDR only (no HDR) |
| Command buffers recording at once | 8. GX2 records in order, so use few |
| Maximum single uniform push | 8 MiB (the ring is 3 regions of 8 MiB) |
| Memory the driver keeps | a uniform ring of **24 MiB** in the application heap (adjustable, see the hints below). Only one GPU device can exist at a time: creating a second one fails with an error |
| Maximum viewport | 8192 × 8192 |
| Render targets | colour and depth targets go to the console's 32 MiB fast memory (MEM1) when they fit, and to main memory otherwise |

### Driver hints

Set with `SDL_SetHint` before you use the feature. `SDL_GPU_GX2_RT_MEMORY` is read each time a texture is created,
`SDL_GPU_GX2_FLIP_WINDING` and `SDL_GPU_GX2_POINT_SIZE` each time a pipeline is created, and `SDL_GPU_GX2_UBO_INVALIDATE` and `SDL_GPU_GX2_FLIP_VIEWPORT` each time a command buffer is acquired:

| Hint | Values | What it does |
|---|---|---|
| `SDL_GPU_GX2_RT_MEMORY` | `mem1`, `mem2`, unset = automatic | Where render targets are placed. `mem1` fails if it does not fit. |
| `SDL_GPU_GX2_FLIP_WINDING` | `0` / `1` | Flips triangle winding if your content appears culled the wrong way. |
| `SDL_GPU_GX2_FLIP_VIEWPORT` | `0` / `1`, unset = `1` | Flips the GX2 viewport vertically so clip-space +Y is up and the origin is the top-left, as SDL_gpu specifies. Set `0` for the old layout (content written with +Y down). Read each time a command buffer is acquired. |
| `SDL_GPU_GX2_POINT_SIZE` | a number | Point size for point lists (the hardware has no per-vertex size here). |
| `SDL_GPU_GX2_UBO_RING_KB` | `64` to `32768` (KiB), unset = `8192` | Size of each of the 3 regions of the uniform ring (default 3 × 8 MiB = 24 MiB). Read when the device is created. Lower it if "Out of memory" appears; a push larger than one region fails. |
| `SDL_GPU_GX2_UBO_INVALIDATE` | `perpush`, `region`, unset | How the uniform cache is invalidated. The default is fastest and validated on the console; **`perpush` is required in Cemu**. |

### Performance (the project's benchmark, on the console)

About **0.74 µs of CPU per draw** with two uniform pushes per draw (calling GX2 directly: 0.24 µs); 2000 draws take 8.9 % of a frame;
10 000 draws per frame hold 60 fps; the GPU time equals direct GX2. This is a micro-benchmark, not a game. Ideas that would
lower it further are in `docs/notes-es/POST_MVP.md` (Spanish notes).

---

## 4. Shaders

The GPU runs **precompiled `.gsh` binaries**; nothing compiles shaders on the console in this project.

- Convert on the PC with `tools/wiiu-shaderc` (GLSL, HLSL or SPIR-V in; `.gsh` out). Rules and error codes: [SHADERS.md](SHADERS.md).
- **One `.gsh` = one vertex shader + one fragment shader.** Create two `SDL_GPUShader`s from the same bytes, one per stage.
- Your shader source must follow SDL_gpu's binding convention (vertex uniforms in set 1; fragment textures in set 2 and uniforms in set 3).
- Shader formats other than `SDL_GPU_SHADERFORMAT_PRIVATE` (SPIR-V, DXIL, MSL…) are **not** accepted by the device.
- Converting the shaders of the public `SDL_gpu_examples`: 16 of 17 pairs convert, through both SPIR-V and HLSL. **The `.gsh` files made from HLSL were
  never compared on screen against those made from SPIR-V** (the console runs used the SPIR-V ones).

---

## Compute

Compute passes work in the driver since [dborth/SDL#4](https://github.com/dborth/SDL/pull/4). The SDL test suite (`gpu_suite`, linked statically)
passed on the console, both linked statically and through the Aroma module. The full list of rules is in
`external/SDL/docs/README-wiiu.md` ("Compute").

- **Hardware only:** Cemu does not execute compute shaders.
- Shaders are compiled from GLSL 450 with `computec`, not with `wiiu-shaderc`:
  `external/SDL/build-scripts/wiiu/build-cafeglsl-wiiu.sh`, then `build-computec.sh` in the same folder.
- All resources of a kernel share one `binding` sequence: samplers, read-only storage textures, read-only storage buffers, writable storage
  textures, writable storage buffers. This is **not** the per-set numbering of SDL_gpu's SPIR-V convention.
- **A kernel cannot read what it writes** inside a dispatch. No atomics. Shared memory works only in limited cases.
- A `uint` written by a shader reaches memory **big-endian**: 8 and 16-bit values packed into it come out in the reverse order of a PC.
- Each writable resource is copied into the export buffer and back on every dispatch, so large ones are expensive.
- Indirect arguments are read by the CPU; if compute wrote them, the CPU waits for the GPU at that point.

---

## 5. Advanced: what's not implemented, and what could be done

### 5.1 Not possible on this hardware / system software (✘)

The driver reports these with a clear error (`SDL_gpu/GX2: not supported: …`) and never hangs.

| Feature | Why | Notes |
|---|---|---|
| Writable storage buffers and storage textures in graphics shaders | the GPU writes memory only through export buffers (compute or stream-out); there is no write path from a normal draw | read-only storage and writes from compute work |
| Texture formats BC6H, BC7, ASTC | the GPU does not have them | BC1–BC5 work |
| Cubemap arrays | GX2 has no such dimension | cubemaps and 2D/3D arrays work |
| HDR / non-SDR swapchain | the console outputs SDR | |
| More than two windows | one per screen | |
| 64-bit shader types, sample-rate shading, multiview, multiviewport | not supported | rejected by the shader tool |
| OpenGL / GLES / Vulkan | no backend; the project's plan does not include one | use `SDL_Renderer` or SDL_gpu |
| System features: audio capture | a non-goal of the SDL port | |

#### Geometry shaders

**The console can run them, this driver cannot.** `SDL_gpu` only has vertex, fragment and compute shaders, on every platform, so there is no
way to create a geometry shader or to attach one to a pipeline through it. `wiiu-shaderc` rejects them (exit code 2), and it rejects
tessellation shaders too.

GX2 itself does support geometry shaders (`GX2SetGeometryShader` in wut). If your app needs one, you have to do it with GX2 directly, outside
this driver, with a compiler that generates them: the standard CafeGLSL does not. [gx2gl](https://github.com/vbarros22/gx2gl), an unrelated
project, reports running them on a console with its [fork of CafeGLSL](https://github.com/vbarros22/CafeGLSL). We have not tested any of
this, nor how GX2 calls of your own behave when mixed with `SDL_gpu` in the same frame.

### 5.2 Not implemented yet, but feasible (○)

These are **ideas analysed on paper; none is built or tested on the console.** Effort figures are estimates.

| Item | What it would take | Unblocks | Effort |
|---|---|---|---|
| **Read/write storage in graphics** (C-3) | Needs stream-out or raw GPU command emission; no general translation | – | high, doubtful |
| **Fused uniform block** (P-2) | `wiiu-shaderc` merges vertex and fragment uniforms into one block | ~0.2 µs per draw | medium; only if a real game is CPU-bound |
| **Reuse unchanged uniforms** (P-1) | Skip the copy when the data is the same as the last push | CPU time per draw | low |
| **Check HLSL-made `.gsh` on screen** (S-1) | A console run comparing both conversion paths | confidence only | low (needs a console) |
| **Better detection of unsupported shader features** (S-3) | Parse the SPIR-V instead of searching its text | clearer errors | low |

The full reasoning for each is in `docs/notes-es/POST_MVP.md` (Spanish working notes).

---

## 6. Platform notes

- **Memory.** SDL sees about 921 MiB. The console's 32 MiB of fast memory (MEM1) is used for render targets by the driver; the rest is
  ordinary memory. In module mode, SDL's and the driver's allocations come from the **app's** heap, not from the small heap Aroma gives its
  modules; the module itself uses about **1.8 MB** of the ~8.4 MB all modules share.
- **CPU.** Three PowerPC cores at about 1.2 GHz, **big-endian**, and no JIT (Aroma cannot run code you generate at run time).
- **Threads and the GPU (in `main`, not in a release yet).** GX2 takes commands from one core only, the one the device was created on. Draws,
  blits and dispatches from a thread that is not fixed to that core are dropped, and its copy work is queued until the next call from that core.
  This includes every thread made with `SDL_CreateThread()`, because it may change cores. The details are in `external/SDL/docs/README-wiiu.md`.
- **The main thread runs on core 1.**
- **Foreground.** When the user opens the HOME menu, the app loses the screen and the fast memory. SDL's Wii U driver releases and re-acquires them for you, and
  pauses and resumes audio (implemented by the port; not specifically tested here). `SDL_EVENT_QUIT` arrives when the system wants the app to close.
  When the HOME menu closes the app, ProcUI is already shut down by the time the event arrives; the driver skips GX2 flush/wait/invalidate calls from then on,
  so the last frame, `SDL_WaitForGPUIdle` and `SDL_DestroyGPUDevice` are safe to call (before 1.0.1 they hung the console).
- **Module mode needs `sndcore2`.** The audio library of the console must be imported by the app. The import library does this
  automatically; if you call the module by hand through `OSDynLoad` you must import it yourself, or opening an audio device hangs.
- **Versions.** SDL is pinned to **3.4.19** (the `wut-port` branch of dborth/SDL at `99f35cb`, which includes the GX2 backend). The module has version 1.0.3 and **ABI version 1**.
  Adding SDL functions does not change the ABI; removing or changing one does, and the app then refuses to start with a clear message.
- **Cemu.** The static build runs in Cemu; the module does not. Cemu differs from the console: it needs
  `SDL_GPU_GX2_UBO_INVALIDATE=perpush`, reading render targets back returns zeros, and cubemap faces can come out mixed. When the two
  disagree, the console is right.
- **Aroma.** Modules are loaded while Aroma starts: after installing or updating `sdl3.wms`, restart the console into Aroma.

---

## 7. Public SDL_gpu_examples on a real console

The 35 examples of [SDL_gpu_examples](https://github.com/TheSpydog/SDL_gpu_examples) were run unmodified (except the file that picks the
shader format and loads the converted shaders), before the driver had compute and indirect draws. Result: **24 run without any driver error, 9 run with the expected "not supported"
warnings, 2 fail to start, none hang.** The 24 were judged correct by eye on the TV; this was a quick review, not a pixel comparison.

| Example(s) | Result | Reason |
|---|---|---|
| ClearScreen, ClearScreenMultiWindow, BasicTriangle, BasicVertexBuffer, CullMode, BasicStencil, InstancedIndexed, TexturedQuad, TexturedAnimatedQuad, Clear3DSlice, CopyConsistency, Texture2DArray, Cubemap, WindowResize, Blit2DArray, BlitCube, BlitMirror, GenerateMipmaps, Latency, DepthSampler, DepthArray, Bloom, UploadStride, TriangleMSAA (ran at 1× before MSAA; not run again since) | ✔ | |
| BasicCompute, ComputeUniforms, ToneMapping, ComputeSampler, ComputeSpriteBatch | ? (warnings before compute existed) | not run again with compute; the shaders must be rebuilt with `computec` |
| DrawIndirect | ? (warning before indirect draws existed) | not run again |
| CopyAndReadback | ✘ warning | storage buffers |
| PullSpriteBatch | ○ not run | read-only storage buffer in the vertex shader: the driver supports it, the shader must be rebuilt with `wiiu-shaderc --storage` (CafeGLSL `wiiu` fork) |
| CompressedTextures | ◐ | BC1–BC5 correct; BC6H/BC7/ASTC do not exist on the GPU |
| CustomSampling | ✘ fails to start | fragment shader uses storage textures |
| TextureTypeTest | ✘ fails to start | needs a cubemap array |

Points of the review worth a second look if something looks wrong: cube-face orientation in `Cubemap`, the outline thickness in
`DepthSampler`, and MSAA in `TriangleMSAA`.

---

## 8. Not tested yet (summary)

USB keyboard and mouse, networking, the system software keyboard, main-callbacks mode, controllers other than the GamePad, reading
files bundled in the `.wuhb`, running the static build and the module on different Aroma versions, and **porting a
real third-party game**. If you try one of these, a report (works / does not work) is a contribution: see [CONTRIBUTING.md](../CONTRIBUTING.md).
