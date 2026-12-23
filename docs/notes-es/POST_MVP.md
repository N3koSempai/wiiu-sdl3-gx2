# Mejoras posteriores al MVP (v1)

**Decisión (18 dic 2026, confirmada por el responsable del proyecto):** estas mejoras NO forman parte del MVP. Se retoman cuando la versión 1 esté estable y documentada. Se registran aquí para no perderlas.

## Requisito para la 1.0.3: renderer `gpu` de SDL sobre el backend GX2 (22 dic 2026)

**Decisión del responsable del proyecto:** subir a `dborth/SDL` (rama `wut-port`) lo necesario para que el renderer `gpu` de SDL (`SDL_Renderer` dibujado con SDL_gpu) funcione en la Wii U con nuestro backend. Es **requisito de la 1.0.3** (con la misma vía que el PR #2: fork propio, PR a `wut-port`, declarar el uso de IA según lo acordado entonces; no hacer push ni abrir el PR sin confirmación).

**Por qué hace falta (comprobado leyendo el código, 22 dic):** en `wut-port` el renderer `gpu` está apagado en la Wii U ("no GX2 render shaders yet"). Encenderlo sin más falla: `SDL_shaders_gpu.c` solo usa shaders PRIVATE si se compila con `SDL_GPU_PRIVATE`, y falta `SDL_render_private_shaders.h`; definir la macro de forma global hace que `SDL_gpu.c` pida un símbolo `PrivateGPUDriver` que no existe.

**Qué se subiría:**
1. Los shaders del renderer (`src/render/gpu/shaders/*.hlsl`) convertidos a `.gsh` y empaquetados en `SDL_render_private_shaders.h` (5 pares vertex+fragment; todos convierten con `wiiu-shaderc`, el avanzado pesa ~8 KB).
2. En `CMakeLists.txt`: `SDL_GPU_PRIVATE=1` solo para `SDL_shaders_gpu.c` en la Wii U, y `SDL_RENDER_GPU` por defecto en ON (o al menos activable sin parches).
3. Decidir cómo se genera el header de forma reproducible para quien no tenga `wiiu-shaderc` (por ejemplo, dejar el header generado en el árbol, como `blit_gsh.h`).

**Estado final (22 dic):** hecho, probado en consola con Snake y subido en el PR a `dborth/SDL` (rama `gx2-wiiu-bundle`). Estado anterior: prototipo local en este repo (`tools/enable-render-gpu.sh`, compilación aparte en `workspace/sdl_build_rgpu`) y `examples/snake` (demo de SDL forzada al renderer `gpu`). **Antes de subir nada:** ronda en consola con `snake` (¿los shaders enlazan bien por separado? ¿el avanzado crea? ¿el botón A es el 0?), y anotar los fallos del backend que aparezcan. Cemu necesita `SDL_GPU_GX2_UBO_INVALIDATE=perpush`, que esta ruta no fija.

### Hallazgo de la primera ronda con `snake` (22 dic 2026): el backend voltea la imagen en vertical

`snake` funcionó en consola (renderer `gpu`, backend GX2), pero el D-pad arriba/abajo parecía invertido. Causa: **la imagen sale volteada verticalmente**. `examples/rgpu_check` (rectángulos de color en las 4 esquinas + textura asimétrica + línea) lo confirma en Cemu: el cuadro rojo (arriba-izquierda) sale abajo-izquierda; rellenos, línea y textura se voltean juntos, el eje X es correcto. Dando igual si los shaders se convierten desde HLSL (glslang) o desde el SPIR-V de SDL (DXC): `SHADER_SRC=spv tools/enable-render-gpu.sh`.

**Causa probable (leída del código, sin corregir aún):** SDL_gpu define NDC con +Y arriba y origen del viewport arriba-izquierda; el backend de Vulkan voltea el viewport (`height = -h`) para cumplirlo. Nuestro backend no voltea nada (`GX2D_SetViewport` pasa el viewport tal cual) y `wiiu-shaderc` usa `--flip-vert-y` (V-7), así que se comporta como Vulkan **sin** ese volteo (+Y de NDC abajo). La suite lo da por bueno (`gpu_suite/scenes.c`: "convención Vulkan: y=-1 arriba"), por eso nunca falló. `docs/SHADERS.md` dice que los shaders de SDL_gpu de otras plataformas valen tal cual: no es cierto para la orientación.

**Corrección (22 dic, probada en Cemu; falta consola):** el driver voltea el viewport (`GX2SetViewport(x, y+h, w, -h)`, como el `height = -h` de Vulkan) en `SetViewport` y en el viewport por defecto del render pass; el blit interno usa el viewport sin voltear. Con eso `rgpu_check` sale como debe y `examples/gpu_orient` (SDL_gpu directo, geometría en la convención de SDL) también: orientación **y** winding/culling coinciden con la especificación sin tocar el winding. Hint `SDL_GPU_GX2_FLIP_VIEWPORT=0` devuelve el comportamiento anterior (para apps que ya compensaron); `gpu_suite` y `gpu_extra` lo fijan en 0 porque su geometría está escrita con +Y abajo (migrarlas a la convención de SDL queda pendiente). Commit local `7a3a942` en la rama `gx2-viewport-flip` del fork (desde `upstream/wut-port`), sin push. Antes del PR: ronda en consola con `gpu_orient`, `rgpu_check`, `snake` y `gpu_suite`; comprobar `BasicTriangle`/`TexturedQuad` de SDL_gpu_examples; documentar el hint en `COMPATIBILITY.md` y corregir lo que `SHADERS.md` dice de la orientación.

## Rendimiento de uniforms del driver SDL_gpu/GX2
Estado actual (V-24): 0,74 µs/draw con 2 pushes, 8,9 % del frame con 2000 draws. H2 cumplida; no hay urgencia.

### P-1. Reutilizar uniforms sin cambios (barata, sin tocar shaders)
- Idea: en `PushUniform`, comparar los bytes con el último push de ese slot; si son idénticos, reutilizar la ranura del anillo anterior (sin copia, sin `DCZeroRange`/`DCFlushRange`, sin volver a enlazar el bloque).
- Funciona con cualquier app y con `.gsh` ya compilados. Útil en juegos reales (matriz de cámara, tinte repetido).
- Pendiente: variante en `gpu_bench` que empuje datos repetidos para medir la ganancia. Estimación sin medir.
- Variante relacionada: copia diferida a draw time (si la app empuja dos veces antes de dibujar, se ahorra una copia).

### P-2. Bloque de uniforms único compartido entre vertex y fragment (plan B)
- Idea: el shader declara un solo bloque (p.ej. mvp + tinte) visible en ambos stages; el driver junta los dos pushes de un draw en una ranura y la enlaza a VS y PS: 1 reserva, 1 copia, 1 flush, 2 enlaces.
- El driver no puede hacerlo solo: cada bloque GX2 necesita dirección alineada a 256 B. Exige que la **herramienta de shaders** fusione los bloques al convertir SPIR-V → `.gsh`.
- Ganancia estimada: ~0,2–0,25 µs/draw (0,74 → ~0,5), sin medir. Solo si ambos stages hacen push en cada draw.
- Riesgos: layout std140 y offsets entre stages, adaptar el hallazgo `uniformBlocks[i].offset` = binding, fallos silenciosos (uniforms cruzados), no beneficia a `.gsh` precompilados.
- Se reabre solo si un juego real queda cerca del límite de CPU.

### P-3. Modo `perpush` como respaldo
- Se conserva `SDL_GPU_GX2_UBO_INVALIDATE=perpush` porque Cemu lo necesita. Revisar si Cemu mejora y se puede eliminar.

## Herramienta de shaders (`wiiu-shaderc`): mejoras para después del MVP (18 dic 2026)
Estado: funciona y pasa 10/10 pruebas; 16/17 pares de SDL_gpu_examples convierten por SPIR-V y por HLSL. Ver `docs/SHADERS.md`.

### S-1. Confirmar en consola los `.gsh` creados desde HLSL (prioridad alta)
- Paquete de `gpu_examples` con los `.gsh` generados desde HLSL en vez de los de SPIR-V; comparar el resultado en pantalla. Es lo único sin confirmar de la Fase 3.
- Riesgo: un shader compila bien pero se ve distinto (uniforms a cero, colores raros). Poco probable, pero sin comprobar.

### S-2. Prueba de imagen automática
- Dibujar un shader y comparar la captura con una imagen esperada (en Cemu o en consola).

### S-3. Detección de funciones no soportadas más robusta
- Hoy se lee el SPIR-V desensamblado con búsquedas de texto. Un caso raro puede pasar y lo atrapa CafeGLSL con un mensaje peor. Pasar a analizar el SPIR-V con una librería (`spirv-tools`) en lugar de `grep`.

### S-4. Dependencias y versiones
- Script de instalación de `glslang`, `spirv-cross` y CafeGLSL para quien empiece de cero.
- `spirv-cross` es de 2021: probar una versión más nueva con shaders modernos.

### S-5. Conversión por lotes y convención flexible
- Compilar carpetas enteras de shaders de una vez.
- Hoy el shader debe seguir los sets/bindings de SDL_gpu; valorar un modo con mapeo configurable.

### S-6. Bloque de uniforms único (P-2)
- Es la misma mejora P-2 de arriba: la herramienta fusionaría los bloques de vértice y fragmento al convertir.

## HDR: qué es posible y qué no (22 dic 2026)

- **HDR de salida (swapchain HDR10 / extended linear): imposible.** La salida de vídeo de la consola es SDR. `COMPATIBILITY.md` ya lo declara así. No se ha encontrado ninguna fuente que diga que un juego de Wii U usara HDR de salida: la hoja de especificaciones de lanzamiento solo lista 720p/1080p/480p/480i por HDMI.
- **HDR interno (render a float + tonemapping a SDR): posible a nivel de chip.** [REG] lista formatos de render target float (`COLOR_16_16_16_16_FLOAT`, `COLOR_32_32_32_32_FLOAT`, `COLOR_10_11_11_FLOAT`, `COLOR_11_11_10_FLOAT`; págs. 158-159) y blending float con `BLEND_FLOAT32` (pág. 161). Detalle y fuentes en `STORAGE_COMPUTE_REFERENCIA.md`, sección "Qué desbloquean las guías de registros".
- **H-1 (pendiente):** escena de HDR interno en `gpu_suite` (target RGBA16F con valores mayores que 1,0 + tonemap a la swapchain) y ronda en consola. Estimación sin medir: medio día.
- **H-2 (pendiente, prueba junto con H-1):** comprobar si el driver acepta `R11G11B10_FLOAT` como render target (4 B/píxel, la mitad que RGBA16F; un target de 1280×720 sería ~3,5 MiB frente a ~7 MiB). En `src/` no se encontró ese formato.
- **H-3 (relacionado):** el ejemplo `ToneMapping` de SDL_gpu_examples falla hoy porque usa compute; reescrito como pasada de fragment (C-4) serviría de prueba.
- **Sobre los juegos de Wii U:** [COP] dice, sin citar ningún juego, que las muestras de 128 bits por píxel permiten "HDR colour quality" y que el HDR "se usará a fondo". Es una opinión divulgativa. Que *Mario Kart 8* o *Super Mario 3D World* usen HDR interno es plausible pero **no está documentado**: no afirmarlo.

## MSAA (22 dic 2026)
- [REG] confirma 1, 2, 4 y 8 muestras (`MSAA_NUM_SAMPLES`, pág. 38) y texturas multimuestra (`SQ_TEX_DIM_2D_MSAA`, `2D_ARRAY_MSAA`, pág. 107). El driver corre hoy a 1× (`TriangleMSAA`). Pendiente: localizar en las guías cómo se resuelve (resolve) el color multimuestra y comprobar si GX2 lo hace (`GX2ResolveAAColorBuffer`, no comprobado aquí).

## Compute, storage buffers (SSBO) e indirect draw: opciones para después del MVP (19 dic 2026)
Ver también `STORAGE_COMPUTE_REFERENCIA.md` (22 dic): GX2 **sí exporta** símbolos de compute y export buffer (faltan solo los headers de wut), así que la premisa de abajo está superada.
**Actualización (22 dic):** el SSBO de solo lectura en vertex/fragment ya está hecho de forma **nativa** (no emulado, C-1 queda descartado) y verificado 6/6 en consola; va en el PR a `dborth/SDL`. Compute, escritura de buffers e indirect siguen pendientes. Estado previo al 22 dic: el driver no los soportaba; se creía que GX2 no exponía compute ni SSBO. Los ejemplos afectados de SDL_gpu_examples dan AVISOS/FALLA (BasicCompute, ComputeUniforms, ToneMapping, CustomSampling, DrawIndirect, ComputeSampler, CopyAndReadback, PullSpriteBatch). La `wiiu-shaderc` los rechaza hoy con código 2. Esto es un análisis previo: **nada está probado en consola** y los esfuerzos son estimaciones.

### C-1. SSBO de solo lectura emulado como textura o uniform block (DESCARTADO: se hizo nativo, ver arriba)
- Reescribir el SPIR-V: `buffer readonly` → `texelFetch` sobre una textura RGBA32F auxiliar (o uniform block, limitado a ~64 KB). El driver copia el contenido del buffer a la textura.
- Desbloquea `PullSpriteBatch` y tablas de instancias en vértice o fragmento.
- Riesgos: layout std430 frente a la textura, límites de tamaño de textura, coste de la copia por frame.

### C-2. Indirect draw leído en CPU (prioridad alta, esfuerzo bajo)
- Leer el buffer de argumentos en la CPU y emitir el draw normal. Desbloquea `DrawIndirect`.
- Limitación: solo si el buffer lo escribe la CPU; si lo escribe un compute, depende de C-4/C-5.

### C-3. SSBO de lectura/escritura en gráficos (esfuerzo alto, dudoso)
- El hardware tiene export de memoria, pero GX2 no lo expone y CafeGLSL no lo genera. Requeriría emitir ISA Latte o PM4 propios.
- Alternativa parcial: stream-out de GX2 (escritura desde el vértice). [REG] (pág. 29) documenta 4 buffers de stream-out y registros `VGT_STRMOUT_DRAW_OPAQUE_*` para dibujar lo ya escrito; es la ruta realista para este caso, no probada. Sirve para casos concretos (p. ej. partículas), reescritos a mano; no es una traducción general.

### C-4. Compute como pasada de fragment, GPGPU clásico (prioridad media, esfuerzo medio-alto)
- Reescribir el SPIR-V: `GlobalInvocationID` sale de `gl_FragCoord`; las storage textures de escritura pasan a render targets/MRT.
- Cubre kernels de un hilo por píxel (BasicCompute, ComputeUniforms, ComputeSampler).
- No admite memoria compartida, barreras ni atomics; los dispatch 3D son incómodos.

### C-5. Emulación de compute en CPU (último recurso, esfuerzo medio)
- Tres núcleos Espresso a 1,2 GHz y sin JIT en Aroma: solo viable convirtiendo SPIR-V a C en la compilación, para shaders conocidos de antemano.
- Lenta pero correcta y fácil de depurar; admite SSBO, atomics y memoria compartida.

### C-6. Compute nativo de Latte (investigación abierta, esfuerzo muy alto)
- La GPU es de la familia R7xx, que en teoría tiene un stage de compute, pero GX2 no lo expone. Habría que enviar PM4 crudo y ensamblar ISA R600 a mano.
- **Actualización (22 dic):** la guía ISA de la R700 confirma que el compute shader existe como tipo de programa y que tiene escritura general a memoria (`MEM_EXPORT`), LDS de 16 kB y grupos de hasta 1024 hilos ([R700] §2.1 pág. 2-2; §3.4.2 pág. 3-9; §2.6.2 págs. 2-15/2-16). **No** tiene atomics sobre memoria global ni barrera de grupo en hardware (llegan con Evergreen: [EG] novedades, pág. PDF 13) ni `MEM_RAT`. Detalle y referencias completas en `STORAGE_COMPUTE_REFERENCIA.md`, sección "Contraste con las guías ISA".
- **Sigue abierto:** cómo se lanza un compute y si Cafe OS lo permite. Se leyeron también [REG] (*R6xx/R7xx 3D Register Reference Guide*, https://www.x.org/docs/AMD/old/R6xx_3D_Registers.pdf) y [ACC] (*R6xx/R7xx Acceleration*, §5.3.1 págs. 28-29): **ninguna documenta un dispatch** (solo hay registros de arranque para ES/FS/GS/PS/VS y solo paquetes de dibujo). Con la documentación pública de esta generación C-6 exigiría ingeniería inversa de `GX2DispatchCompute`. Detalle en `STORAGE_COMPUTE_REFERENCIA.md`.
- No se sabe si Cafe OS lo permite. Proyecto aparte, sin garantías.

### Orden sugerido
C-2 y C-1 → C-4 → C-5 → C-6 (solo si se quiere investigar).
`wiiu-shaderc` tendría que dejar de rechazar con código 2 lo que cada opción pase a soportar (ver S-3).
