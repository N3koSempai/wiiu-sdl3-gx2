# Ronda extra de la Fase 2: guía de pruebas en consola

Todo está en `workspace/sd/`. Copiar a `sd:/wiiu/apps/`: los cinco `.wuhb` **y la carpeta `gpu_examples/`** (lleva imágenes y shaders de los ejemplos).
Orden recomendado (de más a menos importante). Cada app indica qué fotografiar.

| App | Qué prueba | Qué hacer | Qué fotografiar |
|---|---|---|---|
| `gpu_suite_ext.wuhb` | Blit (6 variantes + desde array/3D/cubo), mipmaps generados, subidas/copias/descargas parciales, texturas array/3D/cubo, diagnóstico de cubemap | Esperar (~10 s), pulsar un botón para pasar páginas | Página 1 (resumen y fallos), página 4 (miniaturas), página 3 si hay fallos. **El mensaje de T4 (cubemap) es importante: dice qué cara devuelve cada dirección.** |
| `gpu_extra.wuhb` | GamePad (ventana propia con contenido distinto) y recuperación de MEM1 al pulsar HOME | Mirar el GamePad. Pulsar HOME, esperar ~10 s y volver. Repetir 2 veces. | TV y GamePad antes de HOME y después. Contadores "HOME SALIDAS/ENTRADAS" y los estados A, B, C, D |
| `gpu_examples.wuhb` | Los 35 ejemplos de SDL_gpu_examples uno tras otro (5 s cada uno) | Mirar la TV (el orden está en `docs/COMPATIBILITY.md`, sección 7); R1 salta al siguiente | Las dos páginas finales (tabla). Si la consola se cuelga en un ejemplo, relanzar: lo marca CUELGUE y lo salta (ver `results.txt` en `sd:/wiiu/apps/gpu_examples/`) |
| `gpu_suite.wuhb` | Regresión: las 68 pruebas anteriores + las nuevas, con el driver actual | Esperar, pasar páginas | Solo la página 1 |
| `gpu_bench.wuhb` | Regresión del rendimiento (V1/V2/V3 de uniforms) | Esperar ~1 min | La tabla final |

## Qué debería salir
- `gpu_suite_ext`: casi todo OK. Dudas reales: **cubemap** (T3/T4/B9; en Cemu se ve mezclado) y la miniatura de P2–P4 (en Cemu solo se valida por lectura).
- `gpu_extra`: A, C y D deben quedar en **OK** tras HOME; B (RT en MEM1 dibujado una vez) puede salir **PERDIDO** (es esperado: HOME borra MEM1). Si la app se cuelga o A/C/D fallan, es un fallo del driver.
- `gpu_examples`: se espera lo mismo que en Cemu (19 OK, 11 con avisos por compute/storage/indirect/formatos, 2 que no inician). Lo nuevo que enseñará la consola: cubemap real, MSAA (ClearScreen y similares), `CompressedTextures` con BC1–BC5, rendimiento de `Bloom`.
- Si algo cuelga la consola, anotar en qué app y en qué momento; `gpu_examples` y `gpu_suite*` dejan pistas (`results.txt`, orden de escenas en el log UDP).

## Cómo se construyó (reproducible)
- `tools/fetch-gpu-examples.sh`: clona SDL_gpu_examples, convierte los shaders SPIR-V a `.gsh` y prepara `Content/`.
- `examples/gpu_examples`, `gpu_extra`, `gpu_suite` (`-DGPU_SUITE_CEMU=ON` para Cemu: uniforms por push y sin reutilizar memoria temporal), `gpu_bench`.
- Ejecutar los ejemplos en Cemu: copiar `workspace/examples_content/Content` a `workspace/cemu/data/Cemu/sdcard/` y `tools/cemu-run.sh examples/gpu_examples/build/gpu_examples.wuhb 165 <salida> 2 13`.
