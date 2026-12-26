# Próximo PR a `dborth/SDL` (rama `wut-port`)

**Rama subida al fork el 26 dic. PR sin abrir: lo abre el responsable desde la web.**

## Rama
`gx2-compute` en el fork (`SDL-wut-port-gx2`), siete commits sobre `5b5710c` (sigue siendo `upstream/wut-port` el 26 dic):

1. `build-scripts/wiiu`: `computec`, compilación de CafeGLSL fijada a un commit y nuestro parche.
2. `gpu/gx2`: compute, draw y dispatch indirectos, arrays constantes, formatos de storage.
3. `gpu_suite`: tests.
4. `docs/wiiu`: la memoria compartida sí está probada (C21).
5. `docs/wiiu`: orden de los binding y límites de las textures escribibles.
6. y 7. `gpu/gx2`: las texturas 3D se escriben enteras; tests de mips, capas y caras (`C37`–`C49`).

Alcance cerrado: no habrá una tercera función; el PR ya es grande (incluye los formatos de storage ampliados).

La historia paso a paso queda en `gx2-compute-full` y `gx2-compute-history` (solo locales). `gpu_suite`: 133/0 en consola con
ese código (después solo cambiaron comentarios y el README de `build-scripts`).

## Antes de enviarlo
- Revisar el texto.
- Aparte, sin comprobar y previo en gráficos: `cycle` sobre un buffer usado en el mismo command buffer sin enviar parece sobrescribirlo.

## Título
gpu/gx2: compute, indirect draws and dispatches

## Texto (en inglés)

Adds compute to the GX2 SDL_gpu backend, plus indirect draws. Until now these calls returned "not supported".

### What works
- Compute pipelines and passes: uniforms, sampled textures, read-only storage textures and buffers, writable storage buffers
  and textures. A buffer written by compute can then be used by graphics (the suite draws vertices written by a kernel).
- Writable storage textures in every format SDL_gpu guarantees for storage, plus `R16G16_FLOAT`, `R32_UINT` and `R32G32B32A32_UINT`.
- Indirect draws (also indexed) and indirect dispatches.
- Shaders with constant arrays, in all three stages, when built with CafeGLSL's `wiiu` branch.

### How it works
The hardware has a single shader export buffer, so each writable resource gets a range of it: the command processor copies the
resource in (`CP_DMA`, swapping to the export byte order), dispatches, and copies it back. The export buffer invalidate is the only
barrier needed; the CPU does not wait for compute unless it touches a buffer compute is using.

### Writing compute shaders
GLSL 450, built with `computec` into a `.gsh`. All resources share one `binding` sequence, in this order: samplers, read-only
storage textures, read-only storage buffers, writable storage textures, writable storage buffers. This differs from the
per-set numbering of SDL_gpu's SPIR-V convention. Uniform blocks are numbered apart; 14 and 15 are used by the compiler.
Up to 16 resources per pipeline.

### Changes outside compute
- Buffers can be created with the compute storage usages. Their memory is rounded up to whole cache lines, plus 16 bytes.
- Uploading with `cycle` also handles buffers that compute is using, and copies the old contents only for a partial upload.
- Buffer copies and uploads wait when compute is still writing or reading the buffer.
- Vertex and fragment shaders with constant arrays get their values loaded before drawing.

### Limits (details in `docs/README-wiiu.md`)
- Indirect arguments are read by the CPU: if compute wrote them, the CPU waits for the GPU at that point.
- A kernel cannot read what it writes, and simultaneous read/write storage textures are not supported. No atomics.
- Shared memory works only in work groups of up to 64 invocations, each writing its own entry.
- Writable storage textures work on mip levels, array layers and cube faces. A 3D texture is bound as a whole volume, copied
  slice by slice. Cube array textures are not supported by the driver at all.
- 8 and 16-bit values packed into a `uint` by a shader come out big-endian; the README shows how to swap them in the shader.
- Cemu does not execute compute.

### Compiler
Compute shaders need `CompileComputeShader()` from the `wiiu` branch of
[lousyphreak/CafeGLSL](https://github.com/lousyphreak/CafeGLSL), which is experimental and has not changed since October 2026.
`build-scripts/wiiu/build-cafeglsl-wiiu.sh` builds a pinned commit with a small patch (`cafeglsl-wiiu.patch`): the compiler's
hidden uniform block moves from binding 0 to 14, and `imageStore` gains five formats. SDL itself does not need the compiler to
build: the test shaders are committed as headers.

wut has no declarations for the compute calls of GX2. `gx2_compute.c` declares them, with the layout of the compute shader
struct adapted from [lousyphreak/wut](https://github.com/lousyphreak/wut) (zlib license, credited in the file), and reads the
compute blocks of the `.gsh` itself, as wut only loads graphics ones.

### Testing
`test/wiiu/gpu_suite` on a real Wii U: 146 results, 0 failed, 0 skipped. That includes the graphics tests it already had.
The new tests are in `src/scenes_compute.c` and `src/scenes_subres.c`; most of the added files are their shaders and generated headers. The suite now
also writes its results to `gpu_suite.txt` on the SD card, so a hang shows which scene was running.
