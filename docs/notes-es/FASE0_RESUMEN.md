# Resumen de la Fase 0 (spike de viabilidad) — 17 dic 2026

Entrega según plan §8. **Espera confirmación antes de la Fase 2.**

## Veredicto
**La Fase 0 se cumple y el proyecto es viable.** H1 = SÍ y los criterios de aceptación se cumplieron en Cemu **y en consola real**.
No hay bloqueos abiertos. Los resultados en hardware se obtuvieron con una Wii U real con Aroma (~20 apps de prueba).

## Qué se hizo
- Toolchain Wii U instalado sin pacman (devkitPro por imagen Docker), CMake/wut/WUMS verificados, Cemu 2.6 headless para pruebas.
- CafeGLSL (release precompilado, MIT) + SPIRV-Cross 2021.01.15 + glslang: cadena SPIR-V → GLSL → `.gsh` automatizada (`examples/common/build_shaders.sh`).
- Apps de prueba (`examples/`): `h1_spirv`, `h0_texture`, `h0_texfmt`, `h0_state`, `h0_draw`, `h0_std140`, `h0_mem1` (4 variantes), `h0_bench`.

## Hipótesis
| | Resultado | Evidencia |
|---|---|---|
| **H1** SPIR-V→GLSL→CafeGLSL→.gsh | **SÍ** (hardware) | V-5, V-6, V-10 (std140: 13/13 casos) |
| **H2** capa fina sin pérdida | **Base medida**; falta compararla con el driver (Fase 2) | `tests/bench/RESULTADOS.md` |
| **H3** RT en MEM1, 1080p ≈ 16 MiB | **SÍ** (hardware): 15.94 MiB (1080p) / 7.03 MiB (720p); RT en MEM1 y MEM2 dibujan y se muestrean | V-12, V-22 |
| **H4** tiling con AddrLib | **Matizada:** wut no expone AddrLib. Dos rutas funcionan en hardware: (a) subir a LINEAR y `GX2CopySurface` (recomendada), (b) tiling 1D_THIN1 propio en CPU | V-11, V-15 |
| **H5** ABI estable | Fase 4 | — |
| **H6** límite de exports del módulo | **SÍ** (hardware): 6000 exports cargan y resuelven; sin cuelgue si falta el módulo (error ≠ OK). FindExport es lineal (~120 µs/función con 6000) | B-1 |

## Reglas aprendidas (el driver debe respetarlas)
1. `GX2SetShaderMode(GX2_SHADER_MODE_UNIFORM_BLOCK)` es **obligatorio** en consola (sin él, pantalla gris); Cemu lo ignora.
2. Uniform blocks: palabras de 32 bits con byteswap, alineación 0x100, `GX2Invalidate(CPU|UNIFORM_BLOCK)`; offset = `uniformBlocks[i].offset`.
3. Compilar con `--no-support-nonzero-baseinstance` (si no, `gl_InstanceIndex` falla en Cemu).
4. Convenciones: NDC Y sube, Z de clip -1..1; para semántica Vulkan, `--flip-vert-y --fixup-clipspace` (verificado).
5. Stencil necesita un depth propio D24S8 (el de WHB es FLOAT_R32 sin stencil).
6. Toda memoria escrita por CPU y leída por GPU: `DCFlushRange` (si no, cajas negras).
7. Formatos de 16 bits: byteswap por u16; BC1 con pitch en bloques; mips por nivel con `GX2CopySurface`.
8. Puntos: tamaño con `GX2SetPointSize` (el hardware ignora `gl_PointSize`).
9. MEM1: reservar con `MEMAllocFromFrmHeapEx` **antes** de `WHBGfxInit` (queda con 0 libres). Direcciones `0xF4000000..0xF5FFFFFF`.
10. Tras `GX2ClearColor` o cambiar de RT: `GX2SetContextState`, enlazar color + depth del mismo tamaño, estados y máscara explícitos.

## Cemu vs consola
Cemu sirvió para casi todo, pero **no es oráculo** de: `GX2SetShaderMode`, `gl_PointSize`, caché de CPU, lectura de RT por CPU, rendimiento. Todo eso se debe validar en la consola.

## Incógnitas abiertas
- HLSL real con dxc/SDL_shadercross (prueba **C**), pendiente a petición. (H6 y la carga del `.wms` ya resueltas: B-1.)
- Sin probar: `first_instance ≠ 0` (`GX2DrawEx2`), winding bajo `--flip-vert-y`, cubemap/3D/array, MSAA, MRT, `gl_VertexIndex`.
- Umbral de H2: provisional (D-18), se ajusta con datos del driver.

## Propuesta para la Fase 2
1. Confirmar el umbral de H2 y si se hacen B y C antes o en paralelo.
2. Driver SDL_gpu sobre GX2 por capas, probando cada una en Cemu y consola: dispositivo/swapchain → buffers y vertex input → shaders `.gsh` y uniforms → texturas/samplers → pipelines (estados) → render passes/RT (MEM1) → copias.
3. Cada capa con su app de prueba y, para H2, repetir `h0_bench` contra el driver.
