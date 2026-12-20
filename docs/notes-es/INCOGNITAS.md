# INCÓGNITAS

Lo que aún falta confirmar antes de avanzar. Cada entrada lleva la fase en la que se resuelve.

## Confirmado durante el arranque (fase 0 de verificación)

- Los modos de uniformes de CafeGLSL (AUTO/REGISTER/BLOCK) y la función
  `GX2SetShaderMode(GX2_SHADER_MODE_UNIFORM_BLOCK)` estaban descritos en el plan.
  Confirmados en [Exzap/CafeGLSL](https://github.com/Exzap/CafeGLSL). ✔️
- **Nueva duda:** el plan no dice que Cemu renderiza *sin* llamar
  `GX2SetShaderMode(GX2_SHADER_MODE_UNIFORM_BLOCK)`, pero el hardware real sí la
  exige. Ver qué hace SDL/GPU al respecto (Fase 0 spike, sección "Qué probar dónde").
- Las texturas de GX2 van/swizzled; la conversión con AddrLib sigue pendiente del
  flujo exacto (H4, Fase 2).
- Cemu carga `.wuhb`: sin confirmación directa de las notas de versión (verificado pendiente).
- Cemu **sí NO** carga módulos de Aroma: sin información. No se ha probado (Fase 4).

## Pendientes de las fases

- **Fase 1:** qué controles expone wut (GamePad rumble, Wii Remote; no prometer lo que wut no tiene).
- **Fase 1:** qué resoluciones admite el framebuffer real de GX2 (720p/1080p) y si la ventana del GamePad es opcional.
- **Fase 1:** si el GamePad recibe audio.
- **Fase 1:** formatos de sistema de archivos soportados para SD/USB (NO asumir NTFS/exFAT).
- **Fase 2:** política de asignación de MEM1 (32 MB de eDRAM); plan de contingencia si no alcanza (H3, usar MEM2).
- **Fase 2:** qué comandos de dibujo permite GX2 (instancing).
- **Fase 3:** H1: ✔️ respondida SÍ para UBO/atributos/varyings (ver DECISIONES V-6). Pendiente: samplers, std140 con arrays/structs/mat3, varios UBO, SPIR-V desde HLSL (dxc/shadercross).
  Actualización (18 dic): HLSL real compila con glslang (herramienta `tools/wiiu-shaderc`, `docs/SHADERS.md`); queda la prueba visual en consola de los `.gsh` desde HLSL.
- **Fase 4:** límite real de `WUMS_EXPORT_FUNCTION` por módulo (H6).
- **Fase 4:** si es posible y cómo dar un error comprensible cuando el módulo no está instalado.
- **Fase 4:** qué memoria usa SDL vs. la del driver GPU cuando uno de los dos está en el heap del módulo.

> Nota sobre el formato: el plan llama "módulo .mod" a la entrega; el formato real es
> **`.wms`** (un `.rpl` de `elf2rpl` con firma `AF FE` en el offset 9). Ver
> [WiiUModuleSystem](https://github.com/wiiu-env/WiiUModuleSystem).

## Toolchain: lo aprendido al instalarlo (17 dic)

- `elf2wums` **no existe** (ni herramienta ni paquete). El `.wms` es `elf2rpl` + firma `AF FE`
  en el offset 9. Cualquier instrucción que mencione `elf2wums` o `ppc-w64-wiiu-gcc` es falsa.
- La regla `.wms` de `wums_rules` está parcheada a octal (`\257\376`) porque `dash` no
  interpreta `\x`. Si se reinstala WUMS, hay que volver a parchear y comprobar el offset 9
  con `xxd`; si no, el módulo se construye pero WUMSLoader lo ignora sin decir nada.
- La imagen `devkitppc` trae portlibs **ppc** (zlib, libpng, freetype, harfbuzz, ...) y
  **wiiu** (SDL2 y compañía), pero no todo lo de `wiiu-portlibs`. Si la Fase 1/3 pide algo
  que falta, hay que traerlo por Docker/ghcr o compilarlo.
- CMake con devkitPro: `-DCMAKE_SYSTEM_NAME=CafeOS` es obligatorio (`powerpc-eabi-cmake`
  a secas cae en `Generic-dkP` y el enlace sale sin `_start`).
- Sin confirmar todavía: que el `.wms` generado lo cargue de verdad WUMSLoader en consola
  (Fase 4) y que Cemu acepte el `.wuhb` (Fase 0). El formato y la firma están verificados;
  la carga en runtime no.

### SDL3 y SDL_gpu

- **Fase 1:** el port `dborth/SDL` `wut-port` incluye `src/render/wiiu` y `src/video/wiiu`, pero no
  está probado todavía aquí: hay que comprobar `SDL_Renderer` 2D, audio, GamePad/táctil y las
  resoluciones reales (720p/1080p) en Cemu y en consola. Su release trae `sdl3-wut-smoke-tests.zip`
  con `.rpx` para eso.
- **H5 (ABI de SDL3):** fijar la versión a la del port (`3.4.19` / commit `3696e78`). Si el port
  avanza de serie, decidir si se hace pin o se sigue. Nada garantiza que la ABI de SDL3 sea estable.
- **Fase 2:** ningún proyecto público implementa `SDL_gpu` sobre GX2 hasta la fecha; el diseño del
  driver (MEM1, modo BLOCK, `.gsh`) sale entero de este proyecto.

## Verificado en consola real (17 dic)

- ✔️ `examples/sdl3_minimal` (`.wuhb`, SDL 3.4.19, `SDL_Renderer` GX2) arranca desde Aroma en la Wii U
  real y muestra la secuencia rojo → verde → azul, sin cuelgues. Confirma: toolchain, empaquetado
  `.wuhb`, port `wut-port` de SDL3, vídeo GX2 y renderer 2D en hardware. (Probado en una consola;
  pendiente anotar si se vio en TV, GamePad o ambos.)

## Fase 0: uniforms BLOCK (17 dic) — RESUELTO en consola real

- Ver `docs/notes-es/DECISIONES.md` V-5: location = `uniformBlocks[0].offset`, datos con bytes invertidos por
  palabra de 32 bits. Falta repetir en Cemu para saber si coincide.

## Fase 0: pruebas preparadas (17 dic), pendientes de ejecutar en consola

- `examples/h0_texture`: H4 (tiling) + samplers vía cadena SPIR-V. 4 rutas: lineal directa, tile DEFAULT con
  `GX2CopySurface` (GPU), 1D_THIN1 con tiling de CPU (fórmula propia, **AddrLib no está expuesto en wut**) y NPOT 100x60.
- `examples/h0_mem1`: H3 (tamaños 1080p/720p color+depth, MEM1 libre, RT en MEM1 vs MEM2 muestreado como textura).
- `examples/h0_bench`: H2 base (BATCH vs PERDRAW, 1000/10000 quads, small/large), resultados en pantalla y por UDP.
- Código común en `examples/common` (`h0.h`, shaders `flat`/`tex` por la cadena H1, texto en pantalla con quads).

## Fase 0: pruebas A (semántica GX2 para el driver), preparadas 17 dic — pendientes de ejecutar

- `h0_state`: orientación de Y, rango Z de clip (-1..1 vs 0..1), depth test/write, stencil, blend (alfa y aditivo), cull.
  Decide si el driver necesita `--flip-vert-y` / `--fixup-clipspace` de SPIRV-Cross.
- `h0_draw`: `GX2DrawIndexedEx` U16/U32, instancias por atributo (divisor 1) y por `gl_InstanceIndex`, color UNORM8x4,
  primitivas (strip, lines, line strip, points).
  **Riesgo ya visto en compilación:** SPIRV-Cross traduce `gl_InstanceIndex` a `gl_InstanceID + SPIRV_Cross_BaseInstance`
  y esta última es un **uniform suelto** (en modo BLOCK iría al binding 0, que ya usa el UBO del vértice).
- `h0_std140`: autocomprobación de layouts std140 (float tras vec3, arrays, mat3/mat2, int/uint, struct, varios UBO,
  UBO de 16 KB) con "invertir bytes por palabra".
- `h0_texfmt`: R8, RG8, RGB565, RGBA16F, sRGB8, BC1, mipmaps (POINT), filtros point/linear, wrap/mirror/clamp.
- Sin probar aún (pendientes): cubo / 3D / 2D array, MSAA, MRT, compute/geometry (no soportados), SPIR-V desde HLSL (C),
  módulo Aroma mínimo (B).

## Estado tras correr la Fase 0 en Cemu (17 dic)

- Resuelto SOLO en Cemu (falta confirmar en consola): V-7 a V-12 de `docs/notes-es/DECISIONES.md`.
- **Pendiente en consola real:** las 8 apps h0_* + `h1_spirv_nomode.wuhb` (¿sin `GX2SetShaderMode` llegan ceros?), sobre todo
  `h0_bench` (H2), `h0_mem1` (reserva en MEM1) y los formatos de 16 bits/BC1 de `h0_texfmt`.
- Pendiente de pruebas: `first_instance` != 0 (`GX2DrawEx2`), winding bajo `--flip-vert-y`, cubo/3D/array, MSAA, MRT, `gl_VertexIndex`,
  B (módulo Aroma) y C (HLSL real con dxc/shadercross).

## Pendiente de re-probar en consola (builds corregidos del 17 dic)

`h0_mem1_a`, `_b`, `_c`, `_d` (cuatro variantes; la primera que falle indica el paso que rompe), `h0_draw` (GX2SetPointSize), `h0_texfmt` (variantes con bytes invertidos, BC1 corregido), `h0_state`
(depth D24S8 propio + celdas con banderas Vulkan), `h0_texture` (caché corregida) y `h1_spirv_nomode` (¿sin GX2SetShaderMode llegan
ceros?). `h0_std140` y `h0_bench` ya están cerrados.

- (17 dic) Render a textura en hardware: los cuadros de `h0_mem1_b/c/d` no aparecen; re-probar con los builds nuevos (ver V-22). Resto de la tanda 2 confirmada.
- (17 dic) RESUELTO: render a textura y MEM1 en hardware (ver V-22, cuarta ronda).
- (17 dic) Fase 2: driver GX2 + gpu_suite funcionando en Cemu; falta validar en consola (ver docs/notes-es/GPU_SUITE.md y V-23).
