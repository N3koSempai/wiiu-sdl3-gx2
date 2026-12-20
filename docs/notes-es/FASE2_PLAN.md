# Fase 2: driver SDL_gpu → GX2 (plan de trabajo)

## Decisiones de arranque (D-19)
- **El driver vive FUERA del árbol de SDL.** `external/SDL/CLAUDE.md` prohíbe contribuir a SDL con código generado por IA. No se
  sube nada a SDL ni se modifica su árbol (queda como referencia de solo lectura). SDL ya ofrece el hook para plataformas
  privadas: con `SDL_GPU_PRIVATE` espera un símbolo externo `PrivateGPUDriver` (`SDL_GPUBootstrap`). Nuestro código (`src/gpu_gx2/`)
  lo define y se enlaza junto a `libSDL3.a`. Verificado: SDL compila sin cambios con ese flag (`tools/build-sdl.sh`).
- Formato de shader del driver: `SDL_GPU_SHADERFORMAT_PRIVATE` = `.gsh` (GFD) de CafeGLSL.
- Se reutiliza lo que ya hace el backend de vídeo del port (`SDL_wiiuvideo.h`): una `WIIU_Output` por pantalla con `GX2ColorBuffer`
  en MEM1, `GX2ContextState`, scan buffers, `WIIU_PresentOutputs()` y listener de pérdida de primer plano (HOME).

## Etapas (cada una con su escena en la app `gpu_suite`)
| Etapa | Contenido | Escenas de prueba |
|---|---|---|
| 2.0 | Infraestructura: SDL compilable + `PrivateGPUDriver` mínimo que se registra | `SDL_CreateGPUDevice` no falla |
| 2.1 | Dispositivo, ClaimWindow, swapchain (= color buffer de la salida), command buffer, Submit, fences, clear | colores de fondo, TV y GamePad |
| 2.2 | Buffers, transfer buffers, copy pass (subir/bajar) | triángulo con vértices de un buffer |
| 2.3 | Shaders `.gsh`, pipelines, vertex input, uniforms BLOCK, draw/indexed/instanced | triángulo, quad, uniforms, std140, instancias |
| 2.4 | Texturas (tiling por GPU), samplers, formatos, mips | quad texturizado, formatos, wrap/filtros |
| 2.5 | Estados: depth/stencil/blend/cull, viewport/scissor | cuadrícula de estados (como `h0_state`) |
| 2.6 | Render a textura, MEM1/MEM2, depth propio | RT sampleado, política de MEM1 |
| 2.7 | Bordes: errores explícitos para compute/geometry/tess/storage, HOME (pérdida de MEM1) | pruebas de fallo controlado |
| 2.8 | Benchmark contra `h0_bench` (D-18) y tabla de compatibilidad de `SDL_gpu_examples` | — |

## Cómo se prueba "de una tirada"
Una sola app `gpu_suite` con **muchas escenas que avanzan solas** (y con botón para saltar), cada una con su etiqueta, y **autocomprobación**:
renderiza a una textura, la lee de vuelta con `SDL_DownloadFromGPUTexture` y compara contra el valor esperado → resumen final
OK/FALLO por escena en una pantalla. Las **variaciones de política** (colocación en MEM1/MEM2, subida de texturas por GPU o CPU,
estrategia de uniforms) se recorren **en la misma ejecución** como una matriz, no como apps separadas.


## Estado (18 dic 2026)
2.0–2.7 hechas y verificadas en consola (`gpu_suite`). 2.8: benchmark cumplido (V-24) y tabla de compatibilidad hecha en Cemu (ver `docs/COMPATIBILITY.md`, sección 7); la ronda extra (`FASE2_RONDA_EXTRA.md`) espera resultados de consola: Blit, mipmaps, regiones parciales, array/3D/cubo, GamePad, HOME y los 35 ejemplos.
Pendiente de la Fase 2: MSAA, cubemap (verificar orientación en consola), mipmaps/blit ya implementados.
