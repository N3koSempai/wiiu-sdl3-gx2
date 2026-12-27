# PR a `dborth/SDL` (rama `wut-port`): renderer `gpu`, formatos, MRT, HDR y MSAA

**Estado: listo para enviar cuando se suba el último commit.** Rama `gx2-pr` del fork (`f910f23`), 7 commits sobre `ca2f248` (cabeza de
`wut-port` el 27 dic). El séptimo (cierre desde HOME) está solo en local. El PR lo abre el responsable desde la web: base `dborth:wut-port`,
comparar con `N3koSempai:gx2-pr`.

Sustituye al texto anterior (solo renderer `gpu` y BGRA). La 1.0.3 y la 1.0.4 fijan SDL a commits que son antecesores de esta rama: **no
reescribirla**. MSAA aún no está en ninguna versión de este repositorio.

## Título
gpu/gx2: MSAA, HDR render targets, MRT and fixes for the GPU render driver

## Texto (en inglés)

A batch of GX2 backend work on top of #4: two fixes, the missing render target features and MSAA.

**Fixes**

- **SDL's `gpu` render driver could not be created** (`-DSDL_RENDER_GPU=ON`, off by default). This one is my mistake in #3: the sampler
  binding check added there rejects `texture_advanced`, whose `.gsh` had four texture+sampler pairs for the three slots the driver declares.
  `build_shaders_wiiu.sh` now builds it from a temporary copy of the HLSL where texture `i` only uses sampler `i`. The shared HLSL is not
  changed.
- **`B8G8R8A8` render targets had red and blue exchanged.** Now the color buffer swaps on write (`CB_COLOR_INFO.COMP_SWAP`), and the clear
  color is swapped by hand, since `GX2ClearColor` ignores that field.
- **Only two color targets were written** with three or more fragment outputs: CafeGLSL v1.0.0-rc1 fills `cb_shader_control` wrongly (fixed
  upstream in Exzap/CafeGLSL#16, not released yet). The driver now derives it from `cb_shader_mask`, so existing `.gsh` files work.

- **Closing from the HOME menu could hang** when the application handles events inside a render pass: the next `GX2DrawEx` after the GPU was
  released never returned. The driver already skipped flushes and waits in that state; now it records no GPU commands at all. This is older
  than this PR.

**Features**

- One and two channel color targets (`R8`, `R8G8`, `R16`, `R16G16`, `R32`, `R32G32`), several of which SDL_gpu requires.
- `R11G11B10_UFLOAT` textures and render targets; float targets keep values above 1.0 (HDR rendering; the output is still SDR).
- MSAA 2x, 4x and 8x for color and depth targets, with the `RESOLVE` and `RESOLVE_AND_STORE` store ops.

`A8` and `B5G6R5` are still not available as render targets.

**Tests**

`test/wiiu/gpu_suite` grows from 146 to 210 results. It could also hide results past 160 (they overwrote the last one): the limit is now 256
and exceeding it is a failure.

Tested on a Wii U: `gpu_suite` 210 results, 0 failed; palette, YUV, NV and `ARGB8888` target textures through the render driver; a 720p 4x
target resolved into the swapchain, including HOME and back; HOME and back in the middle of a render pass with 4x `RGBA8` and `BGRA` targets,
and closing from HOME there (`BGRA`). The last commit was tested with that HOME program, not with `gpu_suite` again.
Cemu cannot validate the BGRA, MRT or multisample results.
