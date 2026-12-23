# Storage y compute: referencia de capacidades (22 dic 2026)

Tablas explicativas de todo lo que ofrece SDL_gpu en storage y compute, qué hace el **chip Latte** (no GX2) y cuánto cuesta implementarlo.
Es un análisis previo: **nada está probado en consola**. Complementa `POST_MVP.md` (sección "Compute, storage buffers e indirect draw").

## Corrección de una premisa anterior
`POST_MVP.md` y `COMPATIBILITY.md` dicen que "GX2 no expone compute". Es incorrecto a nivel de símbolos: el `gx2.def` de wut
(`cafe/gx2.def`) lista `GX2DispatchCompute`, `GX2SetComputeShader`, `GX2SetComputeTexture`, `GX2SetComputeSampler`,
`GX2SetComputeUniformBlock`, `GX2SetShaderExportBuffer`, `GX2SetStreamOutBuffer` y `GX2DrawStreamOut`, y `enum.h` de wut define
`GX2_SHADER_MODE_COMPUTE_SHADER = 3`. Lo que falta son las **declaraciones en los headers de wut**, no los símbolos.
Cemu 1.12.1 añadió `GX2SetComputeShader`/`GX2DispatchCompute` (changelog), lo que sugiere que algún juego los usa (inferencia).

## Fuentes y nivel de confianza
- Fork `lousyphreak/CafeGLSL`, rama `wiiu`: README, `cafecompiler/readonly-buffers.md`, `lds-caches.md`. Es la única fuente de detalle técnico.
  El autor afirma que ejemplos de compute corren en hardware real (issue Exzap/CafeGLSL #13); **no hay verificación independiente** y el propio
  README avisa de que compilar offline no valida la ejecución. Es un PoC; upstream (Exzap/CafeGLSL) no tiene compute.
- Nuestra copia local (`external/CafeGLSL`, rc1, `ccf6e1d`) **no trae nada de esto**; adoptarlo implica cambiar la decisión D-14.
- AMD R700 ISA (documento público). Latte es una R7xx muy personalizada: puede no coincidir al 100 %.
- Mi conocimiento, sin verificar aquí: la R700 no tiene UAV/RAT (llegó con Evergreen), por eso escribir memoria pasa por `MEM_EXPORT`.

## Glosario mínimo
- **Storage buffer:** bloque de memoria que el shader lee (y a veces escribe) como una tabla grande; más flexible que un uniform.
- **Storage texture:** imagen que el shader lee o escribe píxel a píxel directamente.
- **Compute shader:** programa de GPU que no dibuja; calcula en paralelo con miles de hilos.
- **Workgroup:** grupo de hilos que pueden cooperar. En Latte las waves son de 64 hilos.
- **VFETCH:** instrucción nativa de la GPU para leer memoria. **MEM_EXPORT:** instrucción nativa para escribir memoria.
- **LDS:** memoria compartida rápida de 16 KiB por SIMD.

## Tabla STORAGE
| Feature | Qué es, en simple | ¿Lo hace el chip? | Dificultad |
|---|---|---|---|
| Leer storage buffer en el **vertex shader** | Consultar una tabla grande mientras se procesan vértices | **Sí**, nativo (`VFETCH`) | Baja-media |
| Leer storage buffer en el **pixel shader** | Lo mismo al pintar cada píxel | **Sí**, nativo | Baja-media |
| Leer storage buffer en un compute | Un cálculo que consume una tabla | **Sí** (misma vía) | Media |
| **Escribir** storage buffer desde compute | El cálculo deja resultados en memoria | **Sí**, por `MEM_EXPORT` | Alta |
| Escribir storage buffer desde vertex/pixel (dibujo normal) | El dibujo también guarda datos | Parcial: stream-out en vertex; pixel no documentado | Muy alta |
| **Leer y escribir** el mismo buffer en un kernel | Modificar datos "en el sitio" | Posiblemente, con lecturas sin caché; CafeGLSL lo rechaza | Muy alta |
| **Atomics** | Contadores compartidos seguros | **No** demostrado; CafeGLSL no lo soporta | Muy alta / dudoso |
| Preguntar el **tamaño** del buffer desde el shader | `buffer.length()` | Se puede simular con un valor guardado | Media |
| Storage texture, solo **lectura** | Leer píxeles exactos sin filtro | **Sí**, como textura normal con `texelFetch` | Baja-media |
| Storage texture, **escritura** | El shader pinta píxeles sueltos | **Sí**, por export a memoria y luego traducir a textura | Alta |
| Storage texture, lectura + escritura | Ambas en la misma imagen | Dudoso | Muy alta |
| Formatos de imagen variados (8, 16, 32 bits) | Escribir RGBA8, RG16F… | Sí, con conversión por software | Alta |
| Indirect draw | La GPU decide cuántos vértices dibujar | **No** nativo (GX2 no lo trae) | Baja si lo escribe la CPU; muy alta si lo escribe un compute |
| Copiar GPU → CPU (readback) | Traer resultados a la CPU | **Sí** (memoria compartida) | Baja-media |

## Tabla COMPUTE
| Feature | Qué es, en simple | ¿Lo hace el chip? | Dificultad |
|---|---|---|---|
| **Lanzar un compute** (dispatch 1D/2D/3D) | Ejecutar N hilos de cálculo | **Sí**: `GX2DispatchCompute` existe | Alta |
| Hilos en grupos de 64 | Los hilos se reparten en grupos | **Sí**: la GPU trabaja en bloques de 64 | Media-alta |
| Grupos distintos de 64 (16×16…) | SDL permite cualquier tamaño | Con truco: CafeGLSL parte el grupo en bloques de 64 | Alta |
| **Leer** buffers y texturas | Datos de entrada | **Sí** | Media |
| **Escribir** buffers | Resultados | **Sí** (`MEM_EXPORT`) | Alta |
| **Escribir** imágenes | Salida como imagen | **Sí**, con copia extra a textura | Alta |
| Uniforms | Constantes del cálculo | **Sí** | Baja-media |
| **Memoria compartida** del grupo | Los hilos cooperan | **Sí**: 16 KiB, con limitaciones | Alta |
| **Barreras** | Sincronizar el grupo | Solo si el grupo cabe en 64 hilos | Alta |
| **Atomics** | Contadores seguros | **No** demostrado | Muy alta / dudoso |
| Comunicación entre hilos (subgroup) | Compartir valores entre vecinos | Parcial | Muy alta |
| Indirect dispatch | El tamaño del cálculo sale de un buffer | No nativo | Alta |
| Varios compute en cadena | Salida de uno como entrada de otro | Sí, publicando la memoria entre pasadas | Alta |
| Compilar GLSL/HLSL de compute | Que `wiiu-shaderc` lo acepte | Fork de CafeGLSL | Media |

## Detalles técnicos del storage de solo lectura (de `readonly-buffers.md`)
- Vertex y pixel shader; solo cargas escalares de 32 bits alineadas, binding estático. Sin escritura, atomics, longitud en ejecución ni bloque dinámico.
- El llamador escribe un descriptor R700 "valid buffer" con un paquete `SET_RESOURCE`: offset `7*binding` (pixel) o `0x460 + 7*binding` (vertex).
  Mismo banco que las texturas: un binding no puede ser a la vez textura y buffer.
- Endianness en el descriptor (`ENDIAN_8IN32` para palabras de 32 bits; el Wii U es big-endian).
- Sin espejo en CPU, sin copias, sin espera; hay que invalidar la caché de texturas del rango antes de leer.
- No usa `GX2SetShaderExportBuffer`: es independiente del compute.

## Hallazgo (22 dic): Cemu no puede ejecutar lecturas de storage buffer
En el analizador de shaders de Cemu (`LatteDecompilerAnalyzer.cpp`) la instrucción `VFETCH` solo se admite para buffers de uniforms
(recursos `0x80`..`0x8F`) y para el anillo de entrada de geometría (`0x9F`); cualquier otro índice cae en un `debugBreakpoint`.
El storage buffer nativo de CafeGLSL usa el banco de **texturas** (índices 0..15 en pixel, `0xA0`+ en vertex), así que en Cemu el
pipeline falla al crearse ("GLSL parsing failed ... 'uf_blockVS' : undeclared identifier"). Consecuencias:
- Las lecturas de storage buffer en vertex/pixel **solo se pueden validar en la consola**.
- En Cemu sí se prueban las storage textures de lectura (son texturas normales), la subida y el readback de buffers.
- Usar el banco de uniforms (`0x80`+) permitiría probarlo en Cemu, pero es otro camino con otros límites de tamaño; no se hace sin decidirlo.

## Verificación en consola (22/12/2026)

La app `examples/storage_read` (6 pruebas autocomprobadas) pasó **6/6 en una Wii U real**: lectura de storage buffer en vertex y
fragment shader, storage texture de solo lectura, actualización de la tabla, readback GPU→CPU y sampler + storage buffer a la vez.
Esto confirma en hardware el camino nativo (descriptor `SET_RESOURCE` + `VFETCH`) y que un pipeline sin atributos de vértice funciona.
Driver en la rama local `gx2-storage-read` del worktree SDL-storage (commit `5726f1c`), pendiente de decidir si se integra.
