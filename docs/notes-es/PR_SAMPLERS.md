# PR a `dborth/SDL` (rama `wut-port`): samplers del renderer `gpu`

**Estado: rama local, sin push. Probado en consola.** Falta corregir la frase "GX2 has one binding per pair" (commit, script y texto).

## Rama
`gx2-render-gpu-samplers` en el fork, un commit (`a53247841`) sobre `ca2f248`:
`render/gpu: one sampler per texture in the Wii U advanced shader`.

Archivos: `src/render/gpu/build_shaders_wiiu.sh` y `SDL_render_private_shaders.h` (solo cambia `texture_advanced_frag_private`).

## El fallo
- El renderer `gpu` no se crea en Wii U (`5b5710c` y `ca2f248`), solo si SDL se compila con `-DSDL_RENDER_GPU=ON` (apagado por defecto).
- GX2 tiene un binding por cada pareja textura+sampler. `texture_advanced` lee `texture1` con `sampler0` o `sampler1`: salen 4 parejas
  para las 3 que declara y enlaza el renderer.
- El desajuste existe desde que se añadieron los `.gsh` del renderer (PR #3). Lo destapó la comprobación de bindings añadida en la
  revisión del mismo PR (`9f71b8834`). Antes de eso, las texturas de paleta, YUV y NV estaban mal enlazadas sin avisar.
- `gpu_suite` no crea el renderer, por eso no lo detectó.

## Comprobado
- El script, sin el arreglo, reproduce los shaders anteriores byte a byte (mismas herramientas).
- El `.gsh` nuevo tiene `texture0sampler0`, `texture1sampler1` y `texture2sampler2` en los bindings 0, 1 y 2.
- Cemu: el renderer se crea y las pruebas básicas de `rgpu_check` se ven bien.
- Cemu **no** puede traducir el shader avanzado (con el antiguo falla igual): paleta, YUV y NV solo se pueden probar en consola.
- Consola (26 dic): el renderer se crea; paleta bien (leída de vuelta); IYUV, YV12, NV12 y NV21 se ven rojos en pantalla, como deben.
  Suite con el módulo recompilado: 146/0. La lectura de vuelta desde el render target da R y B cambiados, también con un relleno
  rojo sin este shader: es un fallo aparte, no de este arreglo.

## Cómo se prueba
`examples/rgpu_check` del repositorio propio: siete cuadrados (paleta nearest, linear y pixel art en verde; IYUV, YV12, NV12 y NV21 en
rojo), leídos de vuelta y anotados como PASS/FAIL en `sd:/rgpu_check.txt`.

## Título
render/gpu: fix the Wii U GPU render driver failing to be created

## Texto (en inglés)

The GPU render driver cannot currently be created on the Wii U when SDL is built with `-DSDL_RENDER_GPU=ON`:

```
SDL_gpu/GX2: sampler 'SPIRV_Cross_Combinedtexture2sampler0' is at binding 3, but the shader declares 3 samplers and 0 storage textures
```

This is a mistake of mine in #3. GX2 has one binding per texture+sampler pair, and `texture_advanced` reads `texture1` with `sampler0` or
`sampler1`, so its `.gsh` had four pairs for the three slots the render driver declares and binds. The sampler binding check added during
the review of #3 turned that into an error; before it, palette, YUV and NV textures were silently bound wrong. I did not run the render
driver again after adding the check.

`build_shaders_wiiu.sh` now builds from a temporary copy of the HLSL where texture `i` only uses sampler `i` (slot `i` already holds the
right sampler), and fails if the shader ends up with any other pairs. The HLSL shared with the other backends is not changed. In the
generated header only `texture_advanced_frag_private` differs.

Tested on a Wii U: the render driver is created, palette textures (nearest, linear, pixel art) read back correctly, IYUV, YV12, NV12 and
NV21 textures show the expected colour on screen, and `gpu_suite` through a module build of SDL: 146 results, 0 failed.
