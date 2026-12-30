# DECISIONES

Decisiones tomadas y por qué. Lo verificado contra fuentes se marca ✔️.

## Arranque

- **D-1. Scaffold del repositorio.** Se creó la estructura que pide la sección 4 del plan:
  `src/platform`, `src/gpu`, `src/module`, `tools/shaders`, `tests`, `examples`, `docs`. ✔️ acuerdo al plan.
- **D-2. Fase 0 = verificación primero, spike después.** No se ejecuta el spike GX2 todavía:
  el toolchain aún no estaba instalado y el plan exige verificar antes de afirmar. Se hace primero la
  verificación documental de sección 3, que es gratis y de bajo riesgo.
- **D-3. No modificar shaders de terceros.** No se tocan los shaders ajenos como si fueran assets del proyecto.
  Coincide con la regla 4 del plan (sin material con copyright).
- **D-4. El toolchain lo instala el responsable del proyecto.** Los scripts del repositorio preparan el lado del
  anfitrión (comprobaciones, variables de entorno) pero no ejecutan instaladores.
- **D-5. Formato real del módulo = `.wms`.** El plan usa "módulo .mod"; el formato de WUMS es `.wms`.
  Se corrige en toda la documentación por coherencia con [WiiUModuleSystem](https://github.com/wiiu-env/WiiUModuleSystem).

## Verificaciones vs. el plan (sección 3)

- **V-1.** Galaxias de uniformes de CafeGLSL (AUTO/REGISTER/BLOCK) + `GX2SetShaderMode(GX2_SHADER_MODE_UNIFORM_BLOCK)`. ✔️ confirmado en Exzap/CafeGLSL.
- **V-2. Corrección H1 / SDL_shadercross.** `SDL_shadercross` acepta HLSL/SPIR-V y emite DXBC, DXIL, SPIR-V, MSL, HLSL. **No emite GLSL.** Por tanto la ruta del plan "SPIR-V → GLSL (SPIRV-Cross) → CafeGLSL → `.gsh`" es correcta: SDL_shadercross NO puede servir de puente a GLSL; hay que usar SPIRV-Cross para pasar SPIR-V → GLSL. El plan ya planteaba SPIRV-Cross, así que H1 se mantiene viable pero *a través de SPIRV-Cross*, no de ShaderCross.
- **V-3. Nuevos matices GX2 detectados (no contradictorios, sí importantes):**
  - En hardware real se **sí** necesita `GX2SetShaderMode(GX2_SHADER_MODE_UNIFORM_BLOCK)` para shaders de CafeGLSL; Cemu renderiza *sin* llamarla. → afecta pruebas Cemu vs. consola (tabla "Qué probar dónde" del plan).
  - Los datos de uniform block deben **byteswap**arse (CPU big-endian, la GPU lee little-endian). → afecta al driver GPU (Fase 2).

## Toolchain (instalación)

> **D-12 y D-13** se verificaron contra las fuentes del port y del binario, no con datos del plan original
> (que en ese punto estaba desactualizado).

- **D-6. devkitPro se instala desde la imagen Docker oficial, no con pacman.** El servidor de paquetes
  de devkitPro no era accesible desde la red de desarrollo, así que `dkp-pacman` no sirvió. Se copió `/opt/devkitpro`
  de la imagen `docker.io/devkitpro/devkitppc` a `$HOME/devkitpro` (sin pacman y sin root). Descartado: compilar devkitPPC desde `devkitPro/buildscripts` (horas de
  compilación para algo que ya viene hecho).
- **D-7. WUMS se construye desde fuente** (`wiiu-env/WiiUModuleSystem` 0.3.6) en `$DEVKITPRO/wums`;
  no es paquete de pacman, como ya decía el plan. ✔️
- **D-8. `wums_rules` se parchea a octal.** La regla original usa `printf '\xAF\xFE'`, que en
  `dash` (`/bin/sh` en Debian/Ubuntu) no interpreta `\x` y escribe los bytes literales
  `5c 78`: el `.wms` se genera pero WUMSLoader lo ignora en silencio. Comprobado: con la regla
  original el offset 9 quedaba `5c 78`; con `printf '\257\376'` queda `AF FE`. ✔️
- **D-9. El prefijo del compilador es `powerpc-eabi-`.** No existe `ppc-w64-wiiu-gcc`; ese
  nombre no aparece en ningún sitio del toolchain real.
- **D-10. `elf2wums` no existe.** No hay tal herramienta ni paquete: el `.wms` es un `.rpl` de
  `elf2rpl` con `AF FE` en el offset 9 (regla de `wums_rules`), como decía el plan.
- **D-11. CMake necesita `-DCMAKE_SYSTEM_NAME=CafeOS`.** Con `powerpc-eabi-cmake` a secas,
  devkitPro cae en la plataforma `Generic-dkP`: no aplica `wut.specs` ni los includes de wut
  (enlace sin `_start` y `elf2rpl` falla). Con `CafeOS`, `wut_create_rpx()` y `wut_create_wuhb()`
  generan `.rpx` y `.wuhb` correctamente. ✔️ Y **no** exportar `wiiuvars.sh` junto a CMake: su
  `-specs=wut.specs` duplicado aborta gcc ("attempt to rename spec 'link'"). Por eso hay dos
  entradas: `tools/wiiu-make.sh` (Makefile, entorno completo) y `tools/wiiu-cmake.sh` (CMake, solo rutas).
- **D-12. SDL3 para Wii U existe: se usa el port de la comunidad, no se escribe el backend desde cero.**
  El plan (sección 3) afirmaba "No existe un port de SDL3 conocido" (dato de un hilo de GBAtemp).
  Es falso a día de hoy: `dborth/SDL` mantiene una rama `wut-port` (SDL3 **3.4.19**, commit `3696e78`)
  para devkitPPC + wut, con backend de vídeo GX2, `SDL_Renderer` GX2, audio, entrada (USB y teclado
  en pantalla), hilos, temporizadores y archivos. Se instaló desde su release de GitHub
  (`wut-latest`) en `$DEVKITPRO/portlibs/wiiu`; compilado contra wut 1.9.2-1, que es exactamente la
  wut instalada (comprobado). La Fase 1 pasa de "escribir el backend" a "usarlo, verificarlo y
  mantener un fork si hace falta parchear algo".
- **D-13. El driver `SDL_gpu` → GX2 no existe en ningún sitio: es trabajo propio.** El port tiene
  `src/gpu/{vulkan,d3d12,metal}` y `src/render/wiiu` (renderer 2D sobre GX2), pero ningún driver GPU
  para GX2. Es el entregable 2 del plan (Fase 2) y el núcleo del proyecto.

## Fase 0: shaders

- **D-14. CafeGLSL se usa desde el release precompilado, no se compila desde fuente.** Es un fork
  de Mesa (meson + bison + flex; bison y flex no estaban disponibles en la máquina de compilación). El release `v1.0.0-rc1`
  trae `glslcompiler` para Linux x86_64 y `libcafeglsl.a` para Linux y Wii U (ppc),
  en `external/cafeglsl-release/`. Es un *release candidate*. El clon del fuente
  (`external/CafeGLSL`, commit `ccf6e1d`) queda como referencia. Licencia: MIT.
- **D-15. CafeGLSL sigue siendo necesario** para shaders arbitrarios de `SDL_gpu`. Los shaders fijos
  (renderer 2D) van en ensamblador Latte con `latte-assembler`. Ver conversación del 17 dic.
- **V-4.** ✔️ `glslcompiler --uniform-mode block -vs tri.vert -ps tri.frag -o tri.gsh` compila un par
  GLSL 330 mínimo (con un `uniform vec4`) a un `.gsh` válido de 1048 bytes (magic `Gfx2`) y
  responde `GX2_SHADER_MODE_UNIFORM_BLOCK`. Prueba en `workspace/shader_test/`. Cuando se use, hay que
  llamar `GX2SetShaderMode(GX2_SHADER_MODE_UNIFORM_BLOCK)` y subir el uniforme en el binding 0.

- **V-5. ✔️ Uniform blocks en hardware real (Wii U + Aroma, 17 dic), con `gx2_triangle` (app ya eliminada; sus resultados quedan en esta entrada).**
  Shader CafeGLSL compilado con `--uniform-mode block`, `GX2SetShaderMode(GX2_SHADER_MODE_UNIFORM_BLOCK)`:
  1. El `location` de `GX2SetPixelUniformBlock` debe ser `pixelShader->uniformBlocks[i].offset`
     (el slot que lee el shader), **no** el índice/binding 0 a mano. Con `location = 0` los datos no
     llegan al shader (en la v1 los dos triángulos salían negros).
  2. Los datos del bloque deben llevar **cada palabra de 32 bits con los bytes invertidos**
     (`__builtin_bswap32` sobre el `float` de la CPU big-endian). Sin invertir, el shader lee ~0.
  3. Los valores llegan correctos: tinte `(1,0,1,1)` se vio como rojo+azul sin verde.
  4. Atributos de vértice (floats nativos big-endian, buffer intercalado, formatos
     `FLOAT_32_32`/`FLOAT_32_32_32`) y `WHBGfxInitShaderAttribute` por nombre funcionan sin ajustes.
  5. TV y GamePad se comportaron igual.
  Pendiente: confirmar el mismo comportamiento en Cemu (no se probó aquí). Implicación para la
  Fase 2: el driver debe copiar cada UBO a memoria alineada a `GX2_UNIFORM_BLOCK_ALIGNMENT` (0x100),
  invertir los bytes por palabra de 32 bits, hacer `GX2Invalidate(CPU|UNIFORM_BLOCK)` y usar el
  `offset` del shader como `location`. (Ojo: invertir por palabra solo es correcto para tipos de
  32 bits; arrays/`mat`/structs std140 hay que revisarlos.)

- **V-6. ✔️ H1 responde SÍ (17 dic), en consola real, con `examples/h1_spirv`.** La cadena
  GLSL 450 (convención SDL_gpu: UBO vértice `set=1`, UBO fragmento `set=3`) → SPIR-V (glslang 15.1, validado
  con `spirv-val`) → GLSL 330 (SPIRV-Cross 2021.01.15, `--version 330 --no-es`) → `.gsh` modo BLOCK
  (CafeGLSL 1.0.0-rc1) produce un shader que dibuja correctamente: `mat4` en el vértice (rotación 90° +
  traslación, orden column-major correcto, no transpuesto) y `vec4` en el fragmento. Los bloques conservan
  nombre (`Xform`, `Tint`). Las mismas reglas de V-5 (location = offset del shader, bytes invertidos por
  palabra de 32 bits) valen para matrices. Script reproducible: `examples/h1_spirv/build_shaders.sh`.
  **Alcance (no extrapolar):** solo probado con UBO + atributos + varyings simples. Sin probar:
  samplers/texturas, `std140` con arrays/structs/`mat3`, varios UBO, MRT, SPIR-V real generado desde HLSL
  (dxc / SDL_shadercross), spirv-cross más nuevo. No se probó en Cemu.
- **D-16. Punto de decisión de la Fase 0 superado en lo esencial:** H1 es "sí", así que no hace falta
  cambiar de estrategia. La Fase 2 sigue sin empezar hasta confirmación (plan, §8) y faltan por
  cerrar en Fase 0: quad texturizado/AddrLib (H4), render target en MEM1 (H3), benchmark (H2).

## Fase 0 en Cemu 2.6 (17 dic, Vulkan/llvmpipe en Xvfb aislado; `tools/cemu-run.sh`, `tools/cemu-run-all.sh`)

Capturas en `workspace/cemu/out/`. **Cemu coincide con la consola en lo ya verificado** (`h1_spirv` idéntico a la foto de
hardware; `gx2_triangle` da el mismo patrón color/negro/rojo+azul/negro). Todo lo siguiente es **solo Cemu**; falta
confirmarlo en consola.

- **V-7. Convenciones de GX2 (h0_state).** Y de NDC sube (vértice y=+0.8 sale arriba, estilo GL). Rango Z de clip es
  **-1..1** (barras z=-0.5, 0, 0.5 visibles; -1.5 y 1.5 recortadas). Por tanto el SPIR-V de SDL_gpu (Vulkan: Y abajo, Z 0..1)
  necesita `spirv-cross --flip-vert-y --fixup-clipspace`: con esas banderas el triángulo sale invertido (azul abajo) y 3 barras
  visibles con z en 0..1. ✔ en Cemu. **Cuidado:** voltear Y invierte el winding; el driver debe compensar `GX2_FRONT_FACE`.
- **V-8. Estados (h0_state).** Depth test LESS, depth write off, blend alfa (SRC_ALPHA/INV_SRC_ALPHA) y aditivo (ONE/ONE),
  cull back/front/none: todos correctos. **Stencil:** el depth de `WHBGfx` es `FLOAT_R32` (0x80E, sin stencil) y el stencil
  se ignora; con un `GX2DepthBuffer` propio `FLOAT_D24_S8` (0x811) **funciona**. El driver debe crear su depth/stencil.
- **V-9. Dibujo (h0_draw).** `GX2DrawIndexedEx` con índices U16 y U32 ✔; instancias con atributo por instancia
  (`GX2AttribStream.type = GX2_ATTRIB_INDEX_PER_INSTANCE`, `aluDivisor = 1`) ✔; color `UNORM_8_8_8_8` con bytes R,G,B,A ✔;
  TRIANGLE_STRIP, LINES, LINE_STRIP, POINTS (con `gl_PointSize`) ✔.
  **`gl_InstanceIndex`: trampa resuelta.** SPIRV-Cross lo traduce a `gl_InstanceID + SPIRV_Cross_BaseInstance` (uniform suelto);
  CafeGLSL lo lee con un `VFETCH` de un recurso sin rellenar (basura) y no se dibuja nada. Solución:
  `spirv-cross --no-support-nonzero-baseinstance` (queda `INT_TO_FLT R0.w`, ✔). Pendiente: `first_instance` != 0
  (`GX2DrawEx2`, `baseInstance`).
- **V-10. std140 (h0_std140).** Los 13 casos salen verdes: float tras vec3 (offset 28), arrays float y vec2 (stride 16),
  mat3/mat2 (columnas de 16 B), int/uint, struct, segundo UBO, UBO de 16 KB. Regla confirmada: "invertir bytes por palabra
  de 32 bits" vale para todos. Los bloques de un shader tienen `offset` 0, 1, 2... (usar `uniformBlocks[i].offset`).
- **V-11. Texturas (h0_texture, h0_texfmt).** Linear directa ✔; tile DEFAULT subida con `GX2CopySurface` desde staging lineal ✔
  (tiling por GPU, ruta recomendada); **tiling 1D_THIN1 por CPU con mi fórmula (bits x0 x1 y0 x2 y1 y2, micro-tile 8x8
  de 256 B) ✔ en Cemu**; NPOT 100x60 ✔; R8, RG8, sRGB8, BC1 ✔; mipmaps (7 niveles, `image` y `mipmaps` en bloques separados,
  subida por nivel con `GX2CopySurface`) ✔; filtros point/linear, wrap/mirror/clamp ✔. **Formatos de 16 bits (RGB565,
  RGBA16F) necesitan los bytes de cada u16 invertidos** al escribirlos desde la CPU big-endian; **RGB565 = R en los bits bajos**
  (R5_G6_B5 little-endian). **BC1:** el `pitch` de GX2 cuenta **bloques**, no texels (64x64 -> pitch 32, 4096 B); los bloques
  se escriben tal cual (c0, c1 y bits en little-endian), sin invertir.
- **V-12. MEM1 (h0_mem1).** Color/depth a 1080p: 7.97 + 7.97 = **15.94 MiB** (H3 del plan, ✔); a 720p: 7.03 MiB.
  `OSGetMemBound(OS_MEM1)` = `0xF4000000`, 32 MiB; heap base de MEM1 = frame heap. **`WHBGfxInit` se queda con todo el heap
  de MEM1** (libre tras init = 0) y coloca los buffers de TV/DRC al inicio. Para usar MEM1 hay que **reservar antes de
  `WHBGfxInit`** (`MEMAllocFromFrmHeapEx`); un RT de 512x512 en `0xF4010000` renderiza y se muestrea bien. El driver
  definitivo debe gestionar MEM1 por su cuenta y no depender de WHB. **`GX2ClearColor` deja estados cambiados** (mi triángulo
  se descartaba en el 2.º pase): tras limpiar hay que volver a fijar depth, color control y cull.
  El TV color buffer en Cemu es **1920x1080** (no 720p).
- **V-13. Benchmark (h0_bench) en Cemu: NO representativo** (llvmpipe, CPU). Solo confirma que corre. Cifras (µs, CPU de envío /
  total): BATCH 1000: 3/30; BATCH 10000: 5/33; PERDRAW 1000: 109/19493; PERDRAW 10000: 578/241402. Esperable: en hardware real
  la GPU hará que la brecha sea mucho menor. H2 sigue sin responderse hasta correrlo en consola.
- **V-3 (matiz).** ✔ Cemu **ignora** `GX2SetShaderMode` (`h1_spirv` sin la llamada se ve igual). Falta confirmar en consola que
  sin la llamada los uniforms llegan en cero (`h1_spirv_nomode.wuhb` está preparado).

## Fase 0 en consola real (Wii U + Aroma, 17 dic) (las fotos no se incluyen en el repositorio)

Se ejecutaron las **primeras versiones** de las apps (copiadas antes de las correcciones hechas tras Cemu). Los colores de las
fotos se ven lavados por la cámara (rojo → naranja, verde → pálido); no es la consola.

- **V-14. Coincide con Cemu** en: orientación Y (azul arriba, estilo GL), rango Z de clip -1..1 (3 barras), depth LESS / write off,
  blend alfa y aditivo, cull back/front/none, stencil ignorado con el depth de WHB (`FLOAT_R32`), indexado U16/U32, instancias por
  atributo, color UNORM8x4, strip/lines/line strip, std140 (**los 13 casos verdes en hardware**), texturas lineal/tile GPU/NPOT,
  R8/RG8/sRGB, filtros point/linear, wrap/mirror/clamp, mipmaps. El buffer de TV es **1080p** también en consola.
  → V-7, V-8, V-9 (salvo lo de abajo), V-10 y V-11 quedan **confirmados en hardware**.
- **V-15. El tiling 1D_THIN1 hecho en CPU funciona en hardware** (cuadro 3 de h0_texture idéntico al lineal). La fórmula
  (micro-tile 8x8 de 256 B, orden de bits x0 x1 y0 x2 y1 y2) es válida en consola real.
- **V-16. Cemu ≠ consola con `gl_InstanceIndex`.** La versión antigua (con `SPIRV_Cross_BaseInstance`) dibujó los 5 triángulos en
  hardware pero **ninguno en Cemu**. Se mantiene `--no-support-nonzero-baseinstance` en el build: funciona en los dos y no depende
  de leer un recurso sin rellenar.
- **V-17. Puntos: la consola ignora `gl_PointSize` del shader** (salen de 1-2 px; Cemu los dibuja de 14 px). Pendiente: probar
  `GX2SetPointSize` (la nueva `h0_draw` dibuja una columna blanca y otra amarilla tras `GX2SetPointSize(14,14)`).
- **V-18. Cajas negras (probable fallo de coherencia de caché, mío).** En hardware aparecen rectángulos negros en R8, en el mip
  de 140 px y rayas en los cuadros 2 y 4 de h0_texture (los que suben por GPU); no se ven en Cemu ni en las rutas hechas solo con
  CPU. Hipótesis: `h0_alloc` hacía `memset` y dejaba líneas de caché sucias (32 B) que se escribían **después** de que la GPU copiara
  la textura, pisándola con ceros. Corregido con `DCFlushRange` tras reservar (por confirmar). **Regla para el driver:** memoria que
  escribe la GPU (copias, render targets) no se toca con la CPU después, y se vuelca la caché antes.
- **V-19. Formatos de 16 bits y BC1** (versión antigua): RGB565 y RGBA16F sin invertir bytes salen mal, igual que en Cemu; BC1 con el
  pitch mal sale a medias. Falta confirmar en consola las variantes corregidas (RGB565 con R en bits bajos y bytes invertidos).
- **V-20. h0_mem1 (versión antigua): pantalla gris sin texto ni error.** No se pudo medir nada. Causa más probable: `GX2ClearColor`
  deja estados alterados (cull) que descartan **todos** los dibujos posteriores, texto incluido (el texto se pintaba al final). La
  nueva versión pinta el texto primero, resetea estados y avanza por etapas (texto → +MEM2 → +MEM1) para ver dónde falla.
- **V-21. Benchmark base (H2) en hardware real**, 120 frames, TV 1080p, vsync (16.54 ms/frame):

  | Config | CPU envío (µs) | GPU total (µs) |
  |---|---|---|
  | BATCH 1000 pequeños | 2 | 1046 |
  | BATCH 10000 pequeños | 2 | 1395 |
  | PERDRAW 1000 pequeños | 243 | 1913 |
  | PERDRAW 10000 pequeños | 2419 | 8445 |
  | BATCH 10000 grandes (64 px) | 2 | 11931 |
  | PERDRAW 10000 grandes | 2419 | 12945 |

  Lectura: un draw con 2 `SetUniformBlock` cuesta **~0.24 µs de CPU** y **~0.7 µs extra de GPU** (≈(8445-1395)/10000). Con quads
  grandes (limitado por relleno) la diferencia cae a ~1 ms (8 %). A 60 fps entran ~20 000 draws pequeños en GPU y ~60 000 en CPU
  antes de agotar el frame. **Umbral propuesto para H2:** el driver SDL_gpu debería quedar a ≤ ~20 % de estas cifras PERDRAW
  (≈0.3 µs de CPU por draw); a confirmar.

- **D-17. Limpieza (17 dic).** Se eliminó la app `gx2_triangle` (experimento v1-v3 de uniforms, superado por `h1_spirv` y `h0_std140`) y
  los binarios ya cerrados de `workspace/sd` (`h1_spirv`, `sdl3_minimal`, `h0_std140`, `h0_bench`). Se conservan las fuentes de
  `h0_std140` y `h0_bench` (sirven como regresión/línea base de H2 contra el driver). `h0_mem1` pasa de "etapas" a **cuatro apps**
  independientes de una sola fuente: `h0_mem1_a` (solo diagnóstico), `_b` (target en MEM2), `_c` (target en MEM1), `_d` (ambos).

- **V-22. Segunda tanda en consola (17 dic, builds con los arreglos).**
  - **`h0_texture`: OK** (4 cuadros iguales; los cuadros negros se debían a líneas de caché sucias → `h0_alloc` con `DCFlushRange`
    queda como regla: toda memoria que lea la GPU se vacía de caché tras escribirla por CPU).
  - **`h0_texfmt`: OK.** R8, RG8, sRGB, BC1 (pitch en bloques), mipmaps, point/linear, wrap/mirror/clamp correctos. Los formatos de
    16 bits (RGB565, RGBA16F) solo se ven bien con byteswap por u16 (las variantes "plain" salen en bandas, como se esperaba).
  - **`h0_state`: OK** en las 10 celdas, incluido stencil con depth propio D24S8 y las celdas con `--flip-vert-y --fixup-clipspace`.
  - **`h0_draw`: OK** (indexado U16/U32, instancias por atributo, `gl_InstanceIndex` con `--no-support-nonzero-baseinstance`,
    UNORM8x4, strip/líneas). **Puntos:** solo se ve el cuadro de `GX2SetPointSize`; el de `gl_PointSize` no → en hardware el tamaño
    de punto debe fijarse con `GX2SetPointSize` (el driver no puede depender del shader).
  - **`h1_spirv_nomode`: pantalla gris completa** → sin `GX2SetShaderMode(GX2_SHADER_MODE_UNIFORM_BLOCK)` los uniform blocks no
    funcionan en hardware. Es **obligatorio** en el driver y en el módulo (Cemu lo ignora, no sirve de oráculo aquí).
  - **`h0_mem1`:** la dirección en MEM1 funciona (RT en `0xF4010000`, reservada antes de `WHBGfxInit`; MEM2 en `0x10CFC800`), el
    texto ya se ve en las 4 variantes (el gris sin texto era el estado sucio). **Pero los cuadros de los render targets no aparecen
    ni en MEM2 (variante B)**, así que el fallo está en el camino común render→textura en hardware, no en MEM1. Cambios para la
    tercera ronda: `GX2SetContextState(TV)` + color/depth + estados explícitos tras los pases a RT (como `h0_state`), y diagnóstico
    por lectura de CPU del target (`GX2DrawDone` + `DCInvalidateRange`, cuenta palabras fondo/triángulo; en Cemu sale 0, solo
    vale en consola).
  - **Tercera ronda (mem1_b/c/d, 17 dic):** el cuadro ya se muestrea (fondo azul) desde MEM1 y MEM2 y la lectura de CPU da
    `FONDO=262144 OTRAS=0`: el **clear sí llega a MEM1 y a MEM2, pero el triángulo no se dibuja** en el target. Prueba siguiente:
    `GX2SetContextState` justo tras `GX2ClearColor`, depth propio de 512x512 enlazado al RT y máscara de canales explícita.
  - **Cuarta ronda (17 dic): CERRADO H3 en hardware.** `h0_mem1_b/c/d` dibujan fondo + triángulo en el target y lo muestrean bien
    (MEM2, MEM1 y ambos a la vez). `_a` es solo diagnóstico (sin targets) y no dibuja cuadros por diseño.
    **Reglas para el driver:** (1) reservar el bloque de MEM1 con `MEMAllocFromFrmHeapEx` ANTES de `WHBGfxInit` (si no, el heap
    queda a 0 libres); (2) tras `GX2ClearColor`/cambio de RT llamar a `GX2SetContextState`, enlazar color y un depth del mismo
    tamaño del target, y fijar estados y máscara de canales explícitos; (3) un RT de 512x512 RGBA8 son 1 MiB (1080p color+depth
    15.94 MiB, 720p 7.03 MiB de 32 MiB); (4) las direcciones de MEM1 son `0xF4000000..0xF5FFFFFF`.

- **D-18. Umbral provisional de H2 (17 dic), confirmado por el responsable del proyecto; ajustable.** Búsqueda externa: no hay referencia SOTA con
  presupuesto por draw para una capa tipo RHI (solo blogs con cifras contradictorias; SDL#11537 recomienda pocas llamadas y medir
  sin validación). Criterio de partida (criterio propio, no estándar): con ~2 000 draws/frame el driver no pasa de ~15 % de CPU
  del frame (≈ ≤ 1 µs/draw) y el tiempo de GPU iguala a GX2 directo (sin estados redundantes). Se mide en consola con `h0_bench`
  portado al driver (6 configs, validación apagada). Se revisa con datos reales en la Fase 2. Sustituye a la propuesta "≤ 20 %".

- **B-1. Prueba del módulo Aroma (H6), preparada el 17 dic** (`examples/b_module`).
  - Lectura del código de WUMSLoader (clon en `external/WUMSLoader`, commit bc7113f): los exports se leen de la sección
    `.wums.exports` (entradas `wums_entry_t` de 12 B: tipo, nombre, dirección) y se guardan en una lista dinámica. **No hay un
    límite de número de exports en el cargador**; los límites reales serían de memoria/tamaño del módulo y de distancia de salto
    (trampolines si >~32 MiB). Los módulos se cargan al arrancar Aroma desde `sd:/wiiu/environments/aroma/modules/` (no los carga
    la app) y las apps los resuelven por `OSDynLoad_Acquire("<export_name>")` + `OSDynLoad_FindExport`.
  - Escalera de módulos `probe500/1500/3000/6000` (cada uno exporta N funciones `probe_fn_i(x)=x+i` y un dato). 6000 → `.wms` de
    300 KiB, sección de exports de 6001 entradas verificada con `readelf`. SDL3 exporta del orden de 1000 funciones: 6000 es margen.
  - App `b_module.wuhb`: carga cada módulo, lee el dato, resuelve las N funciones, las llama y comprueba el valor, mide el tiempo;
    además prueba un módulo inexistente. En Cemu (sin WUMSLoader) los 4 salen "NO CARGADO" y el inexistente da error
    `0xFFFCFFE9` sin colgarse (ruta de ausencia ✔).
  - **Resultado en consola (17 dic): H6 = SÍ.** Los 4 módulos cargaron; en todos el dato exportado se leyó bien y **las N funciones
    se resolvieron y devolvieron el valor correcto** (500/500, 1500/1500, 3000/3000, 6000/6000; 0 no encontradas, 0 valores malos).
    Tiempo de resolver las N con `OSDynLoad_FindExport`: 5.0 ms (500), 45 ms (1500), 181 ms (3000), 718 ms (6000) → crece al
    cuadrado (búsqueda lineal por nombre, ≈120 µs por función con 6000 exports; ≈10 µs con 500). Para ~1000 exports serían
    ~20 ms por única vez: aceptable, pero **las apps deben resolver una sola vez al inicio (o por import en tiempo de enlace) y no
    buscar por nombre en cada llamada**.
  - **Módulo inexistente (`b_module_missing`): sin cuelgue.** En la consola `OSDynLoad_Acquire` devuelve `0xFFFFFFFA` (en Cemu
    `0xFFFCFFE9`): el código de error difiere entre Cemu y hardware, así que la app debe tratar **cualquier valor ≠ OK** como
    "módulo ausente" y mostrar un mensaje claro ("instala el módulo SDL3 en sd:/wiiu/environments/aroma/modules").

- **D-19. Fase 2 arranca (17 dic): el driver GX2 vive fuera del árbol de SDL.** Razón: `external/SDL/CLAUDE.md` prohíbe contribuir
  a SDL con código generado por IA; no se contribuirá nada y el árbol se deja intacto. Mecanismo: `SDL_GPU_PRIVATE` +
  símbolo externo `PrivateGPUDriver`. SDL 3.4.19 (`wut-port`, 3696e78) compila sin cambios con `-DSDL_GPU_PRIVATE=1`
  (`tools/build-sdl.sh`, 7 s). Plan por etapas en `docs/FASE2_PLAN.md`. El driver reutiliza las salidas del backend de vídeo
  (color buffers ya en MEM1, contextos, `WIIU_PresentOutputs`, listener de HOME).

- **D-19b. SUPERADA (21 dic): el driver GX2 vive ahora dentro de SDL.** El owner de `dborth/SDL` (rama `wut-port`) invitó a aportarlo
  como `src/gpu/gx2`; el PR #2 se mergeó (`851b170`). `SDL_SHA` apunta a ese commit, `tools/build-sdl.sh` ya no usa `SDL_GPU_PRIVATE`
  (y desactiva `SDL_RENDER_GPU`, que necesita un header de shaders ausente), el símbolo es `GX2Driver` y `src/gpu_gx2/` se eliminó.
  El módulo de Aroma aísla `gx2_driver.o` junto al resto de `libSDL3.a` (`tools/isolate-sdl.sh`). Los cambios futuros del driver se
  hacen en el fork (`N3koSempai/SDL`) como PR a `wut-port` y luego se sube `SDL_SHA`. La política de no-IA de libsdl-org sigue vigente
  para el SDL oficial.
  **Actualización (25 dic):** el PR #3 se mergeó (`5b5710c`): viewport con +Y arriba, renderer `gpu` de SDL (ahora `SDL_RENDER_GPU=ON`;
  `tools/enable-render-gpu.sh` se eliminó), storage de solo lectura y contexto propio del renderer.

- **V-23. Fase 2, primer driver SDL_gpu → GX2 funcionando (17 dic, Cemu).** Código en `src/gpu_gx2/` (unidad única `gx2_driver.c`:
  `gx2_resource.c`, `gx2_render.c`, `gx2_device.c`), fuera de SDL (D-19). App de pruebas `examples/gpu_suite` (66 escenas
  autoverificables + 5 páginas en TV y GamePad). Reglas aprendidas:
  - **Mapeo de slots:** CafeGLSL conserva `layout(binding=N)` y `layout(location=N)`. `uniformBlocks[i].offset` = binding GLSL (el orden del
    array es **alfabético**, no el de declaración), `samplerVars[i].location` = binding del sampler y `attribVars[i].location` = ubicación GLSL.
    El driver usa "slot SDL = offset/location", nunca "slot = índice en el array" (con 2 bloques daba negro).
  - **`first_instance` ≠ 0:** `GX2DrawEx2(base_instance)` no dibuja lo esperado; se emula desplazando los buffers por instancia
    `first_instance × pitch` (los shaders se compilan con `--no-support-nonzero-baseinstance`). Verificado en Cemu.
  - **Un canal (R8, R16, R32F, SNORM8):** hay que fijar `compMap` = (R,0,0,1); con el mapa identidad GX2 replica R a G y B (sale gris).
  - **Formatos de 32 bits (R32F/RG32F/RGBA32F):** requieren byteswap de 32 bits al subir y bajar (como los de 16 bits requieren el de 16).
    Los 18 formatos de la matriz coinciden con lo esperado en Cemu (R8, A8, RG8, RGBA8, BGRA8 por swizzle, sRGB, B5G6R5, R16 UNORM/FLOAT,
    R32F, SNORM8, BC1...).
  - **Winding:** con el shader `--flip-vert-y` y sin invertir la cara frontal, CULL BACK/FRONT dan lo que dicta SDL_gpu (en Cemu). Hint
    `SDL_GPU_GX2_FLIP_WINDING` queda por si la consola difiere.
  - **Contexto en el render pass:** `GX2SetContextState` ANTES de los clears (el contexto anterior puede apuntar a buffers liberados) y de
    nuevo después, luego color/depth/viewport/estados.
  - **Ventanas:** un `SDL_Window` por pantalla (`SDL.window.create.wiiu.target` = tv/gamepad); se presenta cuando todas las ventanas
    reclamadas dibujaron (o una repite). Un solo command buffer activo a la vez es lo seguro (GX2 graba al instante).
  - **Cemu como oráculo (limitaciones descubiertas):** (1) hay que desactivar `AsyncCompile` (`tools/cemu-run.sh` ya lo hace; `CEMU_ASYNC=true` para
    volver): con la compilación asíncrona Cemu **descarta los primeros draws de cada pipeline nuevo**; (2) `GX2CopySurface` desde un render target
    devuelve ceros a la CPU (la GPU no escribe de vuelta): la suite se calibra en S01 y pasa a validar por miniatura; (3) la caché de texturas de Cemu
    se confunde al reutilizar direcciones de RT con otro tamaño/formato (canales perdidos): la suite no libera texturas en Cemu; (4) el wireframe
    (`GX2_POLYGON_MODE_LINE`) sale relleno en Cemu: pendiente de ver en consola. Logs: `CEMU_LOGFLAG=4611686018427387904` y `OSReport` con el texto
    ya formateado (`grep OSReport` en el log).

- **V-24. H2 cumplida con el driver SDL_gpu/GX2 (18 dic).** Medido en consola (`examples/gpu_bench`, ver `tests/bench/RESULTADOS.md`): 0,74 µs/draw de CPU con push de 2 uniforms por draw (GX2 directo: 0,24), 8,9 % del frame con 2000 draws, GPU igual que GX2 directo, hasta 10000 draws/frame a 60 fps. Claves: anillo de uniforms de 8 MiB por región (el de 1 MiB se agotaba y paraba la GPU), invalidación de la caché de uniforms una vez por región en vez de `GX2Invalidate` por push (-12 %), y `DCZeroRange` antes de escribir cada uniform (-38 %). Defecto = `region_dcz`; Cemu exige `perpush` (hint `SDL_GPU_GX2_UBO_INVALIDATE`).

- **D-20. Mejoras de uniforms fuera del MVP (18 dic).** Reutilización de uniforms sin cambios (P-1) y bloque único VS+FS vía herramienta de shaders (P-2) se anotan en `docs/notes-es/POST_MVP.md` y se desarrollan tras tener la v1 estable y documentada. Decisión del responsable del proyecto.

- **V-25. Ronda extra de la Fase 2 (18 dic).** `Blit` y `GenerateMipmaps` implementados con shaders propios (`src/gpu_gx2/shaders`, `build_shaders.sh`; pipelines por tipo de fuente: 2D, array, 3D, cubo). Subidas, copias y descargas parciales de texturas: GX2CopySurface solo copia niveles enteros, así que se pasa por una superficie lineal con la CPU (las subidas/copias parciales esperan a la GPU; las descargas parciales no). Shaders con contador de referencias (se pueden liberar tras crear el pipeline), uniforms empujables antes de enlazar el pipeline, recursos declarados de más tolerados, guardas ante objetos NULL, 2.ª ventana a la otra pantalla. SDL_gpu_examples corre completo (35 ejemplos) sobre el driver; los shaders SPIR-V precompilados convierten a `.gsh` (16 de 17 pares). Ver `docs/COMPATIBILITY.md`.

## Fase 3: pipeline de shaders
- **D-21. (18 dic) Herramienta independiente `tools/wiiu-shaderc`** (no SDL_shadercross, que no emite GLSL). Acepta GLSL, HLSL (glslang, sin dxc) y SPIR-V; modo BLOCK forzado; rechaza con código 2 y mensaje claro compute/geometry/tessellation/SSBO/storage images/64 bits. Se retiró `ImageQuery` de las comprobaciones: `GetDimensions` lo usa en Bloom/DepthOutline y esos ejemplos funcionan. 10/10 en `tests/shaders`; 16/17 pares de SDL_gpu_examples por SPIR-V y por HLSL. Falta confirmar en consola que los `.gsh` creados desde HLSL se ven igual. Ver `docs/SHADERS.md`. Cierra la Prueba C de la H1 en cuanto a la compilación.

## D-xx (19 dic 2026): los mensajes del código van en inglés
Todo texto que el código muestra o devuelve (`OSFatal` de la librería de importación, `SDL_SetError`/`SDL_Log*` del driver SDL_gpu/GX2, descripción del módulo, trazas de la librería de importación) está en **inglés**, sin acentos (el `OSFatal` de Cafe OS no siempre los dibuja y los usuarios de la librería no hablan necesariamente español). Se tradujeron ~70 mensajes. Los comentarios del código y las trazas de las apps de prueba siguen en español por ahora; la documentación se revisa más adelante.
- **Ojo:** `examples/gpu_suite` y `examples/gpu_examples` comparaban el texto del error (`"no soportado"`); ahora buscan `"not supported"`. Si alguien cambia el texto de `GX2D_UNSUPPORTED`, hay que actualizar ambos.
- **Aviso de compilación (resuelto el 20 dic):** el Makefile del módulo no leía el `.d` de `gx2_driver.o` (compilación unitaria) y conservaba el driver antiguo tras editar `src/gpu_gx2/*.c`. Ahora lo lee, y `gx2_driver_iso.o` depende también de `tools/isolate-object.sh`.

## D-xx (20 dic 2026): nombre y versión de la portlib estática
- **Nombre:** `wiiu-sdl3-gx2`, con `provides=('wiiu-sdl3=3.4.19')` y `conflicts=('wiiu-sdl3')`: sustituye al paquete oficial sin chocar con su nombre; pacman no permite tener los dos y los paquetes que dependan de `wiiu-sdl3` (incluso con versión mínima) siguen satisfechos. Rechazadas: usar el mismo nombre que el oficial (habría que coordinarlo con devkitPro) y un prefijo de instalación aparte (convive, pero cada proyecto tendría que configurarlo a mano).
- **Versión:** la propia del proyecto (`1.0.0`, igual que `WUMS_MODULE_VERSION` del módulo), independiente de la de SDL. La versión de SDL que contiene (3.4.19) va en `provides` y en el README del paquete. Rechazada: seguir la de SDL con `pkgrel` propio (más visible, pero acopla las versiones). Al cambiar la versión, actualizar a la vez `tools/build-portlib.sh` (`PKGVER`), el `PKGBUILD` y `WUMS_MODULE_VERSION`.
- **Por qué 1.0.0 desde el principio (20 dic 2026, decisión del responsable del proyecto):** una versión `0.x` se interpreta como pre-release y muchos sistemas automatizados (gestores de paquetes, notificadores de versiones, CI de terceros) la descartan o la tratan como inestable. Se fija `1.0.0` desde ahora para no tener que corregirlo al publicar; la honestidad sobre lo que no funciona va en las notas de versión (Fase 5, punto 5), no en el número.

## 29 dic 2026: PR #5 mergeado en dborth/SDL

`SDL_SHA` y el pin del PKGBUILD pasan a `99f35cb1c` (`wut-port` de dborth), ya sin arreglos fijados desde el fork. Su árbol es idéntico al
de la rama `gx2-pr`. `tools/ci-build.sh` pasa; el módulo construido con este pin no se ha probado todavía en consola. Trae MSAA, el
trabajo en segundo plano (HOME) y el lock entre hilos. No hay release nueva.
