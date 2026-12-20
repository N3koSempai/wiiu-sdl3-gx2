# gpu_suite: cómo leer los resultados

`examples/gpu_suite/build/gpu_suite.wuhb` (copiado a `workspace/sd/`). Ejecuta ~68 pruebas al arrancar y luego muestra 5 páginas que cambian solas cada 7 s
(cualquier botón pasa a modo manual y avanza). TV y GamePad muestran lo mismo.

| Página | Contenido |
|---|---|
| 1 | Resumen: OK / FALLOS / OMITIDAS y lista de fallos |
| 2 | Todas las pruebas (OK verde, XX rojo, -- omitida) |
| 3 | Mensajes de los fallos y de las pruebas de error explícito (compute, MSAA, storage...) |
| 4 | Miniaturas de las escenas (cada una es un render target muestreado en pantalla) |
| 5 | Matriz de formatos: izquierda lo que se muestrea, derecha el color esperado (deben ser iguales) |

- **En consola real** cada escena se autoverifica leyendo el render target (`SDL_DownloadFromGPUTexture`): PASS/FAIL con el valor leído en el mensaje.
- **En Cemu** la lectura de RT devuelve ceros, así que se detecta en S01 y las escenas se marcan "omitidas"; se validan mirando las miniaturas.
- El cuadrado de abajo a la derecha es un buffer dinámico reescrito cada frame (`cycle=true`): si se mueve y cambia de color, funciona.
- Hints para variar políticas: `SDL_GPU_GX2_FLIP_WINDING` (0/1), `SDL_GPU_GX2_POINT_SIZE`, `SDL_GPU_GX2_RT_MEMORY` (mem1/mem2/auto, se lee en cada creación de textura).

## Resultado en consola real (18 dic 2026)
- Suite completa: 61/68 en la primera pasada. Fallos: formatos de 2 canales (compMap debía ser R,G,0,1), B5G6R5 (alfa debía ser 1) y D1/D2 (expectativa errónea: sin test efectivo gana el último dibujado).
- Corregido; `gpu_suite_review` (solo fallos + D16) pasa **12/12 sin fallos** en hardware. D16 verificado.
- Lectura de RT funciona en hardware (0 omitidas); wireframe y tamaño de punto correctos (los fallos en Cemu eran del emulador).
- Pendiente de confirmar: ventana del GamePad.

## Ronda extra (18 dic 2026): `gpu_suite_ext`
Escenas nuevas (comparten el marco de `gpu_suite`; se incluyen también al final de la suite completa):
- **B1–B6** Blit: 1:1, flip horizontal, flip vertical, escalado x2 lineal, sub-rectángulo con CLEAR, mitad con LOAD.
- **B7–B9** Blit desde una capa de array, un corte 3D y una cara de cubo hacia un RT 2D.
- **M1** Mipmaps generados (64x64, 7 niveles): cada nivel se muestrea con un sampler de LOD fijo; el último debe ser el promedio.
- **P1–P5** Regiones parciales: subida de un parche, subida con pitch de fila, descarga parcial, copia parcial textura→textura, descarga parcial de un RT. Usan texturas normales para que la lectura funcione también en Cemu.
- **T1–T3** Texturas array (3 capas), 3D (4 cortes), cubo (6 caras). **T4** diagnóstico del cubemap con una dirección fija por celda.
El log registra `== ESCENA <nombre>` antes de cada escena para localizar cuelgues.

## Reconfirmaciones en consola (18 dic 2026)
- B6 (blit con LOAD, sub-rectángulo) pasa en `gpu_suite_b6`: 0 fallos. El fallo anterior era un error del test.
- `CompressedTextures` con el loader DDS corregido: imagen correcta en la TV.
