# Mejoras posteriores al MVP (v1)

**Decisión (18 dic 2026, confirmada por el responsable del proyecto):** estas mejoras NO forman parte del MVP. Se retoman cuando la versión 1 esté estable y documentada. Se registran aquí para no perderlas.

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

## Compute, storage buffers (SSBO) e indirect draw: opciones para después del MVP (19 dic 2026)
Estado: el driver no los soporta; GX2 no expone compute ni SSBO. Los ejemplos afectados de SDL_gpu_examples dan AVISOS/FALLA (BasicCompute, ComputeUniforms, ToneMapping, CustomSampling, DrawIndirect, ComputeSampler, CopyAndReadback, PullSpriteBatch). La `wiiu-shaderc` los rechaza hoy con código 2. Esto es un análisis previo: **nada está probado en consola** y los esfuerzos son estimaciones.

### C-1. SSBO de solo lectura emulado como textura o uniform block (prioridad alta, esfuerzo medio)
- Reescribir el SPIR-V: `buffer readonly` → `texelFetch` sobre una textura RGBA32F auxiliar (o uniform block, limitado a ~64 KB). El driver copia el contenido del buffer a la textura.
- Desbloquea `PullSpriteBatch` y tablas de instancias en vértice o fragmento.
- Riesgos: layout std430 frente a la textura, límites de tamaño de textura, coste de la copia por frame.

### C-2. Indirect draw leído en CPU (prioridad alta, esfuerzo bajo)
- Leer el buffer de argumentos en la CPU y emitir el draw normal. Desbloquea `DrawIndirect`.
- Limitación: solo si el buffer lo escribe la CPU; si lo escribe un compute, depende de C-4/C-5.

### C-3. SSBO de lectura/escritura en gráficos (esfuerzo alto, dudoso)
- El hardware tiene export de memoria, pero GX2 no lo expone y CafeGLSL no lo genera. Requeriría emitir ISA Latte o PM4 propios.
- Alternativa parcial: stream-out de GX2 (escritura desde el vértice). Sirve para casos concretos (p. ej. partículas), reescritos a mano; no es una traducción general.

### C-4. Compute como pasada de fragment, GPGPU clásico (prioridad media, esfuerzo medio-alto)
- Reescribir el SPIR-V: `GlobalInvocationID` sale de `gl_FragCoord`; las storage textures de escritura pasan a render targets/MRT.
- Cubre kernels de un hilo por píxel (BasicCompute, ComputeUniforms, ComputeSampler).
- No admite memoria compartida, barreras ni atomics; los dispatch 3D son incómodos.

### C-5. Emulación de compute en CPU (último recurso, esfuerzo medio)
- Tres núcleos Espresso a 1,2 GHz y sin JIT en Aroma: solo viable convirtiendo SPIR-V a C en la compilación, para shaders conocidos de antemano.
- Lenta pero correcta y fácil de depurar; admite SSBO, atomics y memoria compartida.

### C-6. Compute nativo de Latte (investigación abierta, esfuerzo muy alto)
- La GPU es de la familia R7xx, que en teoría tiene un stage de compute, pero GX2 no lo expone. Habría que enviar PM4 crudo y ensamblar ISA R600 a mano.
- No se sabe si Cafe OS lo permite. Proyecto aparte, sin garantías.

### Orden sugerido
C-2 y C-1 → C-4 → C-5 → C-6 (solo si se quiere investigar).
`wiiu-shaderc` tendría que dejar de rechazar con código 2 lo que cada opción pase a soportar (ver S-3).
