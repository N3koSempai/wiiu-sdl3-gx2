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
- Que la R700 no tiene RAT (llegó con Evergreen) y que escribir memoria pasa por `MEM_EXPORT`: **verificado contra las guías ISA, ver la sección "Contraste con las guías ISA"** (refs [R700], [EG]).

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

## Contraste con las guías ISA de AMD (22/12/2026)

Se leyeron tres guías públicas de AMD. Citas con sección y página **impresa** del documento (salvo donde se indica "pág. PDF"). Son referencias de la familia R7xx;
Latte es una variante personalizada y no se sabe cuál chip exacto de la familia es, así que lo que sigue vale para "R7xx en general", no está probado en Latte.

| Afirmación | Fuente |
|---|---|
| El compute shader (CS) existe como tipo de programa de la R700: "A generic program that uses its thread ID as an index to perform gather reads, arithmetic computation, and scatter writes" | [R700] §2.1 Program Types, pág. 2-2 |
| Escritura general a memoria desde un shader: "The R770 family supports a general memory export in which shader threads can write to arbitrary addresses". Sin sincronización ni orden entre hilos; hace falta un flush antes de leer lo que escribió otro hilo; solo buffer lineal (sin tiling) | [R700] §3.4.2 Memory Writes, pág. 3-9 (instrucción `MEM_EXPORT`) |
| Lectura y escritura generales: "The R700 family supports a general memory export (read and write) ..." | [R700] §3.4.3 Memory Reads, pág. 3-10 |
| LDS de 16 kB por SIMD; grupos de 1 a 1024 hilos; la lectura se calcula en el kernel, la escritura se fija al compilar | [R700] §2.6.2 Local Data Share, págs. 2-15 y 2-16 |
| Atomics en R700 limitados: solo reducción atómica por registros de cláusula y escrituras de LDS dentro de una cláusula ininterrumpible. No hay atomics sobre memoria global | [R700] §2.6 (págs. 2-14 a 2-16) |
| La palabra `RAT` y las instrucciones `MEM_RAT*` **no aparecen** en R600 ni en R700; sí en Evergreen (`MEM_RAT`, `MEM_RAT_CACHELESS`, `MEM_RAT_COMBINED_CACHELESS`) | [R600], [R700] (búsqueda de texto sin resultados); [EG] instrucciones CF (pág. PDF 145) |
| La sincronización de grupo en hardware para compute es nueva en Evergreen: "Added work-group synchronization in hardware for compute shaders (CS)" | [EG] lista de novedades, pág. PDF 13 |
| LDS de 32 kB con 32 unidades de atomics enteros en Evergreen (en R700 son 16 kB y sin esas unidades) | [EG] §2, pág. 2-20 |
| `GDS` (memoria global compartida): 0 apariciones en R700, 85 en Evergreen | [R700], [EG] (búsqueda de texto) |
| En R600 "compute shader" solo aparece en el glosario | [R600] glosario (pág. PDF 343) |

**Consecuencias para las tablas de arriba:**
- Las filas "Escribir buffers" por `MEM_EXPORT` y "Memoria compartida" (16 KiB) tienen respaldo en [R700]: la afirmación de que el chip lo permite es coherente con la documentación de AMD. Sigue sin estar probado en Latte ni en Cafe OS.
- Las filas **Atomics** y **Barreras**: [R700] no ofrece atomics sobre memoria global ni sincronización de grupo en hardware (eso llega con Evergreen). Se mantiene "No demostrado"; en R7xx la barrera solo se puede lograr con la restricción de grupo de 64 hilos que ya anota CafeGLSL.
- **Storage texture de escritura** y **buffers de escritura** desde un compute nativo irían por `MEM_EXPORT` (scatter) y no por RAT. No hay "UAV" en esta generación.

**Hueco: cómo se lanza un compute.** Las tres guías ISA describen el código de shader, no el procesador de comandos. Se leyeron además [REG] y [ACC], donde se esperaba encontrar el despacho, y **tampoco lo documentan**:
- [REG] (registros 3D, rev. 1.0, 26 ene. 2009) define registros de arranque de programa solo para las etapas ES, FS, GS, PS y VS (`SQ_PGM_START_ES/FS/GS/PS/VS`, `SQ_PGM_RESOURCES_*`, `SQ_PGM_CF_OFFSET_*`). **No hay registros de arranque para un CS.** Las apariciones de "compute" en el texto son la palabra "computed" y no tratan del tema.
- [ACC] (rev. 1.0, 29 abr. 2009), §5.3.1 "Type-3 Packet Summary", págs. 28-29: los paquetes de dibujo son `DRAW_INDEX_IMMD_BE`, `INDEX_TYPE`, `DRAW_INDEX`, `DRAW_INDEX_AUTO`, `DRAW_INDEX_IMMD`, `NUM_INSTANCES` y `MPEG_INDEX`. **No hay ningún paquete de dispatch** (ni `DISPATCH_DIRECT` ni `DISPATCH_INDIRECT`). Lo más cercano a "indirecto" es `INDIRECT_BUFFER` (0x32), que es un salto a otro búfer de comandos y no un dibujo indirecto.
- Conclusión: con la documentación pública de AMD de esta generación (ISA R700 + registros 3D + acceleration) **se sabe que el CS existe, pero no se sabe cómo lanzarlo**. Cualquier ruta nativa de compute en Latte requeriría ingeniería inversa de lo que hace `GX2DispatchCompute` (símbolo que existe en wut, ver arriba) o de lo que hacen otros controladores. Esto no se ha investigado y no lo afirmo.

## Qué desbloquean (o confirman) las guías de registros (22/12/2026)

Páginas = numeración impresa de [REG] (rev. 1.0, 26 ene. 2009). Todo es **a nivel de chip R6xx/R7xx**: no está probado en Latte ni en la consola, y el driver actual no lo usa salvo donde se indica.

| Tema | Qué dice la guía | Fuente | Estado en el proyecto |
|---|---|---|---|
| **HDR interno** (render a float) | Formatos de render target: `COLOR_16_FLOAT`, `COLOR_16_16_FLOAT`, `COLOR_16_16_16_16_FLOAT`, `COLOR_32_FLOAT`, `COLOR_32_32_FLOAT`, `COLOR_32_32_32_32_FLOAT`, `COLOR_10_11_11_FLOAT`, `COLOR_11_11_10_FLOAT` | [REG] campo `FORMAT` de `CB_COLORn_INFO`, págs. 158-159 | `COMPATIBILITY.md` lista float de 16/32 bits de 1, 2 y 4 canales. **`R11G11B10_FLOAT` no se encontró en `src/`**: probablemente no expuesto. Sin escena de prueba HDR en `gpu_suite` |
| Blending sobre float | `BLEND_FLOAT32` usa precisión de 32 bits; es **obligatorio** para componentes float de más de 16 bits. `BLEND_CLAMP` debe ser 0 con tipos float | [REG] `CB_COLORn_INFO`, pág. 161 | Sin probar |
| **MSAA** | `MSAA_NUM_SAMPLES` admite 1, 2, 4 y 8 muestras; hay texturas `SQ_TEX_DIM_2D_MSAA` y `2D_ARRAY_MSAA` | [REG] pág. 38 (muestras), pág. 107 (dimensiones) | El driver corre a 1× (`COMPATIBILITY.md`). Falta localizar el *resolve* |
| **Stream-out** | 4 buffers (`VGT_STRMOUT_BUFFER_BASE/SIZE/OFFSET_0..3`, `VGT_STRMOUT_VTX_STRIDE_0..3`) y registros para dibujar lo escrito (`VGT_STRMOUT_DRAW_OPAQUE_BUFFER_FILLED_SIZE`, `_OFFSET`, `_VERTEX_STRIDE`) | [REG] pág. 29 | GX2 ya exporta `GX2SetStreamOutBuffer` y `GX2DrawStreamOut` (ver arriba). Reabre C-3 (parcial) y una forma de dibujo cuyo conteo calcula la GPU |
| **Queries de oclusión por hardware** | El evento `ZPASS_DONE` escribe los contadores ZPASS a memoria: "Used to support DX10 occlusion queries" | [REG] evento 21, pág. 8 | SDL_gpu no expone queries de oclusión: no aplica |
| **Cubemap arrays: no** | Las dimensiones de textura son `1D`, `1D_ARRAY`, `2D`, `2D_ARRAY`, `2D_MSAA`, `2D_ARRAY_MSAA`, `3D`, `CUBEMAP`; no hay cubemap array | [REG] pág. 107 | Coincide con el límite documentado |
| **Dibujo indirecto puro: no** | Paquetes de dibujo: `DRAW_INDEX_IMMD_BE`, `INDEX_TYPE`, `DRAW_INDEX`, `DRAW_INDEX_AUTO`, `DRAW_INDEX_IMMD`, `NUM_INSTANCES`, `MPEG_INDEX`; `INDIRECT_BUFFER` salta a otro búfer de comandos, no es un dibujo indirecto | [ACC] §5.3.1, págs. 28-29 | Coincide con el límite documentado |

**Lo más rentable de probar primero:** el formato `R11G11B10_FLOAT` (4 bytes por píxel, la mitad que RGBA16F) y una escena de HDR interno en `gpu_suite`, en una sola ronda de consola.

## Guía para otras sesiones: cómo buscar en las referencias

Los PDF están en la carpeta privada `private/referencias/` (ignorada por git: no se publican). Si no están, hay que descargarlos a mano de las URL de la sección siguiente (x.org lleva un control antibots que impide descargarlos por línea de comandos).
Método usado: `pdftotext -layout <archivo>.pdf <salida>.txt` y buscar con `grep -n`. Para la página impresa de [REG] y [ACC], buscar la línea `Proprietary <n>` del pie.

| Pregunta | Dónde mirar |
|---|---|
| ¿Qué instrucciones tiene el shader / el ISA de las etapas? | [R700] (más fino para Latte); [R600] es la generación anterior; [EG] es la siguiente (para ver qué **no** tiene R7xx) |
| ¿Qué registro configura X (formato de target, blending, MSAA, stream-out, arranque de shaders)? | [REG] — buscar por nombre de registro (`CB_COLOR0_INFO`, `VGT_STRMOUT_*`, `SQ_PGM_START_*`) |
| ¿Qué paquetes PM4 existen? | [ACC] §5.3.1 (lista) y §5.3.x (formato de cada paquete) |
| ¿Qué dimensiones/formatos de textura? | [REG] `SQ_TEX_DIM_*` (pág. 107) y campos de recursos de textura |
| ¿Cómo se organiza la consola (memoria, GPU7/GX2)? | [COP] — solo divulgación, no usar como prueba |
| Palabras que NO dan resultado y no hay que volver a buscar | `DISPATCH` (sin paquete ni registro), `SQ_PGM_START_CS` (no existe), `RAT`/`MEM_RAT` en R600/R700 (solo Evergreen) |

**Caveat:** los términos como "compute" en [REG] son falsos positivos de la palabra "computed". Las guías describen familias R6xx/R7xx; Latte puede diferir.

## Referencias

- **[R700]** AMD, *R700-Family Instruction Set Architecture*, rev. 1.0a (feb. 2011), © 2009 AMD. https://www.amd.com/system/files/TechDocs/R700-Family_Instruction_Set_Architecture.pdf (copia en x.org: https://www.x.org/docs/AMD/old/R700-Family_Instruction_Set_Architecture.pdf)
- **[R600]** AMD, *R600 Instruction Set Architecture*. https://www.amd.com/content/dam/amd/en/documents/radeon-tech-docs/instruction-set-architectures/R600_Instruction_Set_Architecture.pdf
- **[EG]** AMD, *Evergreen Family Instruction Set Architecture*. https://www.amd.com/content/dam/amd/en/documents/radeon-tech-docs/instruction-set-architectures/AMD_Evergreen-Family_Instruction_Set_Architecture.pdf
- **[REG]** AMD, *Radeon R6xx/R7xx 3D Register Reference Guide*, rev. 1.0 (26 ene. 2009). https://www.x.org/docs/AMD/old/R6xx_3D_Registers.pdf (leída el 22/12: sin registros ni paquetes de compute, ver arriba)
- **[ACC]** AMD, *Radeon R6xx/R7xx Acceleration*, 29 abr. 2009 (programación del motor 3D). https://www.x.org/docs/AMD/old/R6xx_R7xx_3D.pdf (leída el 22/12: lista de paquetes PM4 solo con dibujo, sin dispatch)
- **[COP]** R. Copetti, *Wii U Architecture: A Practical Analysis*. https://www.copetti.org/writings/consoles/wiiu . Sección de la GPU: dice que la GPU7 es de la familia R700 (según fail0verflow), que GX2 está basada en OpenGL 3.3 y que lista "Compute Shaders" entre las operaciones disponibles. Es una fuente divulgativa: no cita ningún juego ni prueba, y llama "estandarización" de compute a algo que OpenGL 3.3 no incluye (compute entró en 4.3). **No usar como evidencia de que el compute funcione en la consola.**

## Actualización (25 dic 2026): firmas y prueba mínima (sin ejecutar en consola)
- El fork `lousyphreak/wut` (zlib) declara `GX2DispatchCompute`, `GX2SetComputeShader`, `GX2SetShaderExportBuffer`, las funciones de
  recursos de compute y las estructuras `GX2ComputeShader` y `GX2DispatchParams`. El "hueco: cómo se lanza un compute" queda cubierto
  por `GX2SetShaderModeEx(COMPUTE)` + `GX2DispatchCompute` (no hace falta PM4 propio). `libwut.a` ya exporta los símbolos.
- Cemu implementa `GX2DispatchCompute` solo en parte y no tiene `GX2SetShaderExportBuffer`: compute solo se puede validar en consola.
- Compilador: `tools/wiiu-computec`. Prueba: `examples/compute_probe` (pendiente de consola). Tests de PC: `tests/compute`.
- **Consola (25 dic): compute funciona.** `compute_probe` pasa T1 y T2 (export buffer, buffer de solo lectura, uniform block, grupos 2D
  de 8×4). El dispatch no cuelga la GPU.
- El export buffer se escribe en **little-endian**.
- Los contadores del dispatch se leen por la caché de texturas: hay que invalidar `CPU | TEXTURE` sobre `GX2DispatchParams` antes de cada
  dispatch. Con solo `CPU`, el shader leía los de un dispatch anterior en la misma dirección.
- Lo que quedaba sin probar se comprobó con `compute_checks` (abajo).

## `compute_checks` en consola (25 dic 2026): 6 de 7
- **Pasan:** dibujar vértices escritos por compute; 3 buffers de escritura en la misma región de export; un kernel que lee la salida de
  otro; lectura de textura; escritura de imagen RGBA8 (export lineal y `GX2CopySurface` a textura con tiling); memoria compartida y barrera
  en grupos de 64.
- **Falla la 1:** tras un dispatch, restaurar modo de shader y context state **no basta** (el dibujo no sale); reemitiendo todo el estado
  gráfico sí. El driver debe reemitir el estado tras un compute. No se ha aislado qué parte se pierde.
- **Diseño pendiente para el driver:** lo que escribe compute queda en **little-endian** y lo que sube la CPU en big-endian. Los vértices se
  leen bien con `GX2_ENDIAN_SWAP_NONE`, pero un kernel que escriba solo parte de un buffer lo dejaría mezclado, y el readback de CPU
  necesita intercambiar bytes.

## Orden de bytes: resuelto (25 dic, `compute_checks` 9 de 9)
- **`CP_DMA` funciona** enviado con `GX2CopyDisplayList`: `0xC0044100, src, CP_SYNC (1<<31), dst, 0, bytes | (2<<24)` (intercambio en
  destino, 8 en 32), seguido de `GX2DrawDone`. La codificación del intercambio en origen no llegó a probarse (la primera ya funcionó).
- **Escritura parcial correcta:** copiar el buffer a la región de export con intercambio, dispatch, copiar de vuelta con intercambio. Los
  shaders no cambian y los buffers quedan siempre en big-endian.
- Alternativa también verificada: un kernel de copia que lee con el intercambio del descriptor. No se usará mientras `CP_DMA` baste.
- Sin medir: coste de las dos copias, y `CP_DMA` sin `GX2DrawDone` inmediato (sincronización dentro de un command buffer).

## C3: compute en el driver, verificado en consola (25 dic)
- Rama local `gx2-compute` del fork de SDL. `gpu_suite`: **109 resultados, 0 fallos**, incluidas las 97 anteriores y C01–C12.
- La sincronización rápida (`SDL_GPU_GX2_COMPUTE_SYNC=wait`, PM4 `WAIT_UNTIL`) también pasó (C09–C12), con dispatches de hasta 256
  hilos. Con cargas tan pequeñas no demuestra que la espera sea correcta: falta una prueba con dispatches largos antes de hacerla la
  sincronización por defecto.
- Sin implementar: storage textures de escritura, dispatch indirecto, memoria compartida probada desde el driver.

## Ronda de las tres apps (25 dic, consola)
- **`compute_image`: PASS 8/8** (verde, plasma visible). Las storage textures de escritura (C4) quedan verificadas: RGBA8, R32F,
  RGBA32F, RGBA16F, escritura parcial, mip, capa de array y `cycle`. RG16F, RG32F y los formatos UINT no se probaron.
- **`compute_stress`: no concluyente** (amarillo). 0 palabras malas en los tres modos, incluido el control `none`. Hipótesis sin
  comprobar: el `GX2Invalidate(EXPORT_BUFFER)`, que el control sí emitía, ya espera al shader; o el dispatch es demasiado corto.
  Para la próxima: control que omita también ese invalidate y medir el tiempo del dispatch sin la lectura.
- **`compute_spritebatch`: FALLA.** 0 de 8192 sprites correctos, 431 ms por frame, animación a saltos. No llegó a medirse el modo
  `wait` (se salió antes).
  - **Causa probable (leída, sin verificar en consola):** el driver enlaza los buffers de solo lectura de compute con
    `DATA_FORMAT=32` (13). CafeGLSL exige el formato del vector más ancho que lee el kernel (`cafecompiler/readonly-buffers.md`,
    "Compute vectors"): 32_32 (29), 32_32_32 (47) o 32_32_32_32 (34). Con 13, un `vec4` llega incompleto: el tamaño del sprite
    sería 1.0 y 8192 cuadrados enormes explican los 431 ms.
  - El `.gsh` no guarda esa reflexión. Arreglo propuesto: enlazar siempre 34 en compute y comprobar en consola que las lecturas
    escalares, también las últimas palabras del buffer, siguen bien.
  - Ni `gpu_suite` ni las sondas leían vectores: solo `uint[]`.

## Segunda ronda de las apps (25 dic, consola)
- **`compute_spritebatch`: PASS.** Lecturas de 1, 2 y 4 palabras completas (67/67, 66/66, 68/68); 8192/8192 sprites en los dos
  modos. 12,53 ms por frame con la sincronización por defecto y 11,49 ms con `wait` (8192 sprites, sin vsync). Confirma el arreglo
  de `DATA_FORMAT=34`.
- **`compute_stress`: sigue sin ser concluyente.** 0 palabras malas en `cpu`, `wait`, `none` y `unsafe` (sin espera ni flush).
  - Hipótesis sin comprobar: algo posterior al dispatch ya sincroniza. El driver llama a `GX2SetShaderExportBuffer`,
    `GX2SetShaderMode` y `GX2SetContextState` antes de copiar los resultados, y el cambio de modo reescribe registros de
    configuración (`SQ_CONFIG`, visto en `gx2_shaders.cpp` de decaf-emu, que no muestra una espera explícita).
  - El tiempo "0.0 ms" por dispatch es un error de la app: el driver ya espera al grabar, antes de arrancar el cronómetro.

## Sincronización de compute, medida con `examples/compute_fence` (25 dic, consola)
- Invalidar la caché de export (`GX2Invalidate(EXPORT_BUFFER)`) basta para que la copia posterior (`CP_DMA`) espere a un
  dispatch de 26 ms. Sin la invalidación la copia sale vacía. El fence de fin de pipeline también funciona, pero no hace falta.
- Un dispatch lanzado tras dibujar con otro context state activo pierde 3/4 de la salida (no llega ni 500 ms después).
  `WAIT_UNTIL`, `PS_PARTIAL_FLUSH` y `GX2DrawDone` no lo evitan; activar el contexto propio sí. El driver ya lo hacía.
- `CS_PARTIAL_FLUSH` rompe los dispatches siguientes: no usar. Un timestamp `TOP` llega con el compute en marcha.
- Con esto el driver ya no espera desde la CPU en ningún dispatch (rama `gx2-compute`), pendiente de la `gpu_suite` en consola.

## Ronda final de compute (25 dic, consola)
- `gpu_suite`: **110 resultados, 0 fallos, 0 saltados**, con el driver sin esperas de CPU (C01–C13).
- `compute_bench` (resultados verificados, 0 palabras malas en los tres modos):

| 64 dispatches por frame | CPU grabando | ms por frame |
|---|---|---|
| Driver nuevo, separados | 0,58 | 19,34 |
| Driver nuevo, fusionados en uno | 0,17 | 16,69 (tope de 60 Hz) |
| Anterior, `wait`, separados | 1,07 | 19,35 |
| Anterior, espera de CPU, separados | 22,96 | 23,09 |

- Los ms por frame se quedan en 16,69 en casi todos los escenarios: tope de refresco pese a pedir `IMMEDIATE`. El modo antiguo
  con espera de CPU baja de ese tope y no sé por qué. Por debajo de 16,7 ms la columna no distingue nada.
- Repartir la zona de export no merece la pena con lo medido: solo se nota con decenas de dispatches por frame.

## C14–C17 (25 dic, consola): 114 resultados, 0 fallos, 0 saltados
- Corregido: un upload posterior en el mismo command buffer podía adelantarse a la lectura de un dispatch (lo destapó quitar
  las esperas de CPU).
- Una subida completa con `cycle` tras un compute ya no detiene la CPU.
- Dibujar, postprocesar con compute y volver a dibujar en el mismo command buffer funciona sin esperas.
- **Limitación a documentar en el PR:** los datos empaquetados de 8 y 16 bits que escribe un compute quedan en big-endian
  (`0xffff0000` como `UBYTE4_NORM` es amarillo; en PC, azul).
