# Próximo PR a `dborth/SDL` (rama `wut-port`): preparado en local

**Sin push ni PR hasta que el responsable lo confirme.**

## Rama
`gx2-compute` en el fork (`SDL-wut-port-gx2`), tres commits sobre `5b5710c` (sigue siendo `upstream/wut-port` el 26 dic):

1. `build-scripts/wiiu`: `computec`, compilación de CafeGLSL fijada a un commit y nuestro parche.
2. `gpu/gx2`: compute, draw y dispatch indirectos, arrays constantes, formatos de storage.
3. `gpu_suite`: tests.

La historia paso a paso queda en `gx2-compute-full` y `gx2-compute-history` (solo locales). `gpu_suite`: 133/0 en consola con
ese código (después solo cambiaron comentarios y el README de `build-scripts`).

## Antes de enviarlo
- Revisar el texto y la declaración de IA: no se encontró la del PR anterior, la de abajo es nueva.
- Aparte, sin comprobar y previo en gráficos: `cycle` sobre un buffer usado en el mismo command buffer sin enviar parece sobrescribirlo.

## Título
gpu/gx2: compute, indirect draws and dispatches

## Texto (en inglés)

Adds compute to the GX2 SDL_gpu backend, plus indirect draws. Until now these calls returned "not supported".

### What works
- Compute pipelines and passes: uniforms, sampled textures, read-only storage textures and buffers, writable storage buffers
  and textures.
- Writable storage textures in every format SDL_gpu guarantees for storage, plus `R16G16_FLOAT`, `R32_UINT` and `R32G32B32A32_UINT`.
- Indirect draws (also indexed) and indirect dispatches.
- Shaders with constant arrays, in all three stages, when built with CafeGLSL's `wiiu` branch.

### How it works
The hardware has a single shader export buffer, so each writable resource gets a range of it: the command processor copies the
resource in (`CP_DMA`, swapping to the export byte order), dispatches, and copies it back. The export buffer invalidate is the only
barrier needed; the CPU does not wait for compute unless it touches a buffer compute is using.

### Limits (details in `docs/README-wiiu.md`)
- Indirect arguments are read by the CPU: if compute wrote them, the CPU waits for the GPU at that point.
- A kernel cannot read what it writes. No atomics. Shared memory only in work groups of 64.
- 8 and 16-bit values packed into a `uint` by a shader come out big-endian; the README shows how to swap them in the shader.
- Cemu does not execute compute.

### Compiler
Compute shaders need `CompileComputeShader()` from the `wiiu` branch of
[lousyphreak/CafeGLSL](https://github.com/lousyphreak/CafeGLSL), which is experimental and has not changed since October 2026.
`build-scripts/wiiu/build-cafeglsl-wiiu.sh` builds a pinned commit with a small patch (`cafeglsl-wiiu.patch`): the compiler's
hidden uniform block moves from binding 0 to 14, and `imageStore` gains five formats. SDL itself does not need the compiler to
build: the test shaders are committed as headers.

### Testing
`test/wiiu/gpu_suite` on a real Wii U: 133 results, 0 failed, 0 skipped.

### AI use
This code was written mostly by AI under my supervision; what is listed as working was run on a physical console.
