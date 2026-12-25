# Qué va al PR de `dborth/SDL` (rama `wut-port`) y qué no

> **Histórico.** El PR #3 se mergeó el 25 dic 2026 (`wut-port` = `5b5710c`). El estado que se describe abajo es el anterior.

Nota de control (22 dic 2026) para no mezclar el trabajo de pruebas con lo que se sube. **Nada de esto se ha enviado**: sin push ni PR hasta que el responsable lo confirme (misma vía que el PR #2: fork propio, rama desde `upstream/wut-port`, uso de IA declarado según lo acordado entonces).

## Estado de referencia
- `wut-port` = `851b170` (incluye el backend GX2, PR #2). Es lo que fija `tools/fetch-externals.sh`.
- Fork de trabajo: una carpeta local del fork (remotos `origin` = fork, `upstream` = dborth).

## PR A: viewport volteado (corrección del backend) — LISTO como commit local
- Rama `gx2-viewport-flip` del fork, commit `7a3a942`, desde `upstream/wut-port`. Toca solo `src/gpu/gx2/`: `gx2_render.c`, `gx2_blit.c`, `gx2_device.c`, `gx2drv.h` (4 archivos, +21/−3).
- Qué hace: SDL_gpu define NDC con +Y arriba; el backend pasaba el viewport sin voltear y los shaders se convierten con `--flip-vert-y`, así que la imagen salía volteada en vertical. `SetViewport` y el viewport por defecto del render pass se voltean (`GX2SetViewport(x, y+h, w, -h, ...)`); el blit interno usa el viewport sin voltear. Hint `SDL_GPU_GX2_FLIP_VIEWPORT=0` devuelve el comportamiento anterior.
- Evidencia: `examples/rgpu_check` (antes: cuadro rojo abajo-izquierda; después: arriba-izquierda), `examples/gpu_orient` (orientación y winding/culling según la especificación) y Snake en consola. Probado en Cemu y en consola (22 dic 2026): Snake, `gpu_orient`, `rgpu_check` y `gpu_suite` con la corrección, todo correcto (confirmado por el usuario). `BasicTriangle` y `TexturedQuad` de SDL_gpu_examples (sin modificar, escritos con +Y arriba) también salen bien en Cemu 2.6 con la corrección: triángulo con rojo abajo-izquierda, verde abajo-derecha y azul arriba; quad con la imagen derecha y en la esquina superior izquierda (PointClamp, uv 0..4), 0 errores. Nota: la tabla final de `examples/gpu_examples/src/main.c` sale al revés porque dibuja con la geometría anterior (+Y abajo); es de la herramienta de prueba, no del driver, y está pendiente de migrar junto con `gpu_suite`/`gpu_extra`.
- No incluir en el PR: ejemplos, `tools/`, `docs/`. Se enlazan desde la descripción.

## PR B: renderer `gpu` de SDL en la Wii U — SIN PREPARAR (requisito de la 1.0.3)
Hoy solo existe como prototipo local en `external/SDL` (sin commitear):
- `CMakeLists.txt`: 3 líneas tras `set(HAVE_RENDER_GPU TRUE)` que compilan **solo** `src/render/gpu/SDL_shaders_gpu.c` con `SDL_GPU_PRIVATE=1` en la Wii U. (Definir la macro de forma global haría que `SDL_gpu.c` pida el símbolo `PrivateGPUDriver`, que no existe.) Falta decidir si además `SDL_RENDER_GPU` pasa a ON por defecto en la Wii U.
- `src/render/gpu/SDL_render_private_shaders.h` (archivo nuevo, generado): 7 arrays `.gsh` (5 pares vertex+fragment convertidos con `wiiu-shaderc` desde los `.hlsl` de SDL). Decidir cómo se genera de forma reproducible (dejar el header generado en el árbol, como `blit_gsh.h`).
- Depende del PR A: sin el viewport volteado el renderer sale al revés.

## Cómo está contaminado `external/SDL` ahora mismo (22 dic)
`git -C external/SDL status` muestra: `CMakeLists.txt` y los 4 archivos de `src/gpu/gx2/` modificados (idénticos al commit `7a3a942` del PR A, salvo el CMake, que es del PR B) y el header de shaders sin seguimiento. `tools/enable-render-gpu.sh` regenera el header y reaplica el parche de CMake, así que ese estado se reconstruye en cualquier momento.

Para probar otras cosas sin arrastrar esto: no editar `src/gpu/gx2/` ni `CMakeLists.txt` en `external/SDL`; hacer los cambios del driver en el fork (rama aparte desde `upstream/wut-port`, no sobre `gx2-viewport-flip`) y copiarlos a `external/SDL` solo para compilar. Para volver al árbol limpio (hacerlo a mano y a propósito, descarta esos cambios): `git -C external/SDL checkout -- CMakeLists.txt src/gpu/gx2` y borrar `src/render/gpu/SDL_render_private_shaders.h`.

## Antes de enviar cualquiera de los dos
Documentar el hint en `COMPATIBILITY.md`, corregir lo que `SHADERS.md` dice de la orientación, y subir `SDL_SHA` y el pin del PKGBUILD cuando se acepte el PR. `gpu_suite` y `gpu_extra` fijan el hint en 0 (su geometría usa +Y abajo): migrarlos queda pendiente.

## Incluir `wiiu-shaderc` en el fork: pendiente de hablar con dborth (22 dic 2026)

El responsable del proyecto hablará con dborth sobre incluir la herramienta. **No se propone nada hasta su respuesta.**

**Por qué importa.** Con solo el fork de dborth: el driver y sus shaders internos (blit, mipmaps) y la suite de `test/wiiu` funcionan porque llevan los `.gsh` ya compilados; el PR B añadiría los `.gsh` del renderer `gpu`, así que `SDL_Renderer` sobre `SDL_gpu` correría sin herramientas extra. Pero el device solo acepta `SDL_GPU_SHADERFORMAT_PRIVATE` (`.gsh`): no acepta SPIR-V, HLSL ni GLSL. Quien escriba shaders propios no tiene cómo convertirlos con el fork solo. La salida manual existe (CafeGLSL de Exzap, público, más glslang y SPIRV-Cross, como `examples/gpu_suite/build_shaders.sh`), pero exige acertar con `--flip-vert-y`, `--fixup-clipspace` y el modo uniform block. `wiiu-shaderc` encapsula eso.

**Qué hay que decirle.**
- Qué es: script bash (`tools/wiiu-shaderc`) que encadena glslang, `spirv-val`, una comprobación de funciones no soportadas, SPIRV-Cross y `glslcompiler` de CafeGLSL; entrada GLSL, HLSL o SPIR-V, salida `.gsh`. Ver `docs/SHADERS.md`.
- Dependencias externas, no incluidas: glslang, SPIRV-Cross, CafeGLSL (binario publicado por Exzap, mezcla de licencias permisivas; el repo tiene `tools/fetch-externals.sh` con versión y SHA-256 fijados). El script en sí sería zlib.
- Alternativas a incluirla en el árbol: enlazarla desde la documentación y los PR (como los ejemplos), o dejarla en un repo aparte.
- Precedente: el PR #2 ya incluyó `test/wiiu`, que no es el driver.

**Si dborth acepta**, decidir antes: ubicación (`tools/` o `build-scripts/`), cómo se obtienen las dependencias sin meter binarios, y que la herramienta no sea requisito para compilar SDL. **Si no acepta**, el fork debe documentar al menos que los shaders se convierten con una herramienta externa y dónde conseguirla.

**Trabajo previo que mejora el caso** (en nuestro repo, sin subir): el modo GLSL de OpenGL (aceptar `#version 330` con uniforms sueltos, como los shaders de SuperTux, sin reescribirlos a la convención Vulkan de SDL_gpu).


(22 dic 2026) Documentación del PR A hecha en este repo: hint `SDL_GPU_GX2_FLIP_VIEWPORT` en `docs/COMPATIBILITY.md` y orientación en `docs/SHADERS.md`. Pendiente solo: pin `SDL_SHA`/PKGBUILD tras aceptarse el PR.

## Rama combinada para el PR (22/12/2026)

Rama local `gx2-wiiu-bundle` en el worktree del fork (sin push, sin PR), sobre `wut-port` (`851b170`), con tres commits independientes:

1. `7a3a942` viewport volteado (PR A, probado en consola y Cemu).
2. `6736623` shaders `.gsh` precompilados del renderer `gpu` + CMake (PR B, requisito 1.0.3).
3. `540064d` storage buffers y texturas de solo lectura (verificado 6/6 en consola con `examples/storage_read`).

Compila (`workspace/sdl_build_bundle`). Los tres commits están probados en consola (el renderer `gpu` con Snake también, con el binario `examples/snake/prebuilt/snake.wuhb`).

**Estado (22 dic): PR abierto por el usuario** hacia `dborth/SDL` (base `wut-port`, cabecera `N3koSempai:gx2-wiiu-bundle`), en espera de revisión. Cuando se acepte: subir `SDL_SHA` al nuevo commit de `wut-port`, `pkgver`/`_sdl_commit` en `packaging/wiiu-sdl3-gx2/PKGBUILD`, activar `SDL_RENDER_GPU` y sacar la versión nueva (1.0.3). Si dborth pide cambios, aplicarlos en `gx2-wiiu-bundle`.
