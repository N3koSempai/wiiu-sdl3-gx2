# Próximo PR a `dborth/SDL` (rama `wut-port`): borrador

**No se abre todavía.** Agrupará unas tres funciones, como el anterior. Sin push ni PR hasta que el responsable lo confirme.

## Estado
| # | Función | Rama | Estado |
|---|---|---|---|
| 1 | Compute en el driver GX2 | `gx2-compute` (local) | Lista: `gpu_suite` 129/0 en consola |
| 2 | Draw y dispatch indirectos | `gx2-compute` (local) | Lista: C18–C22 pasan en consola |
| 3 | Por decidir | | |

- `gx2-compute`: tres commits sobre `5b5710c` (driver y documentación; tests; compilador `computec`). La historia paso a paso queda en
  `gx2-compute-history` (solo local).
- Las funciones siguientes pueden salir de `gx2-compute` o de `upstream/wut-port` y juntarse al final.

## Pendiente antes de abrirlo
- Repetir `gpu_suite` en consola con la rama final, ya con las tres funciones juntas.
- Posible fallo previo en gráficos, sin comprobar: `cycle` sobre un buffer usado en el mismo command buffer sin enviar parece
  sobrescribirlo. Si se confirma, es un arreglo aparte.

## Texto del PR: parte de compute (en inglés, para revisar)

### Compute for the GX2 SDL_gpu driver

Adds compute pipelines and passes: uniforms, sampled textures, read-only storage textures and buffers, and writable storage
buffers and textures. Until now these calls returned "not supported".

**How it works.** The hardware has a single shader export buffer, so each writable resource gets a range of it: the command
processor copies the resource in (`CP_DMA`, swapping to the export byte order), dispatches, and copies it back. The export
buffer invalidate is the only barrier needed; the CPU does not wait for compute unless it touches a buffer compute is using.

**Limits** (details in `docs/README-wiiu.md`): indirect draws and dispatches read their arguments on the CPU, no atomics, a kernel cannot read what it writes, shared
memory untested, packed 8 and 16-bit data comes out big-endian, Cemu does not execute compute.

**Shaders** need `CompileComputeShader()` from the `wiiu` branch of lousyphreak/CafeGLSL, which is experimental (pinned commit plus a small patch of ours). `build-scripts/wiiu/build-computec.sh` builds the compiler.

**Testing.** `test/wiiu/gpu_suite` on a real console: 129 results, 0 failed, 0 skipped, including long kernels consumed by
another dispatch, a CPU upload and a draw, and a draw / compute / draw post-process in one command buffer.

*(Añadir la declaración de uso de IA con la misma fórmula que en el PR anterior.)*
