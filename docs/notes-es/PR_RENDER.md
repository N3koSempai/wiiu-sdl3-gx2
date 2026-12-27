# PR a `dborth/SDL` (rama `wut-port`): renderer `gpu` y render targets BGRA

**Estado: el PR espera a MSAA.** La rama a enviar será `gx2-hdr` (fcb3e29), que contiene `gx2-render-fixes` más HDR, MRT y formatos de 1 y 2
canales; el título y el texto de abajo hay que ampliarlos antes de abrirlo.

## Rama
Tres commits sobre `ca2f248` (cabeza: `705be17`):
1. `render/gpu: one sampler per texture in the Wii U advanced shader`
2. `gpu_suite: B8G8R8A8 render target tests`
3. `gpu/gx2: write B8G8R8A8 render targets in BGRA order`

La 1.0.3 fija SDL a esa cabeza y la 1.0.4 a la de `gx2-hdr`. **No reescribir la rama después del push**: la release apunta a ese commit.
Cuando el PR se mergee, `SDL_URL`/`SDL_SHA` y el `PKGBUILD` vuelven a `dborth/SDL`.

## Comprobado
- Consola: `gpu_suite` 156 resultados, 0 fallos (146 anteriores + 10 de BGRA). `rgpu_check`: paleta, IYUV, YV12, NV12, NV21 y un render
  target `ARGB8888` mostrado en pantalla, bien.
- Las pruebas BGRA sin el arreglo: 8 fallos de 10 (con la creación de esos targets permitida, como la ve el renderer).
- La rama difiere del código probado solo en el texto de un comentario del script de shaders.
- Sin probar: HOME dentro de un render pass con un target BGRA. Cemu ignora `COMP_SWAP` y no sirve para validar el arreglo.

## Título
gpu/gx2: fix the GPU render driver on the Wii U and BGRA render targets

## Texto (en inglés)

Two fixes for the GX2 backend, both found by running SDL's `gpu` render driver again (`-DSDL_RENDER_GPU=ON`, off by default).

**The render driver could not be created** (my mistake in #3):

```
SDL_gpu/GX2: sampler 'SPIRV_Cross_Combinedtexture2sampler0' is at binding 3, but the shader declares 3 samplers and 0 storage textures
```

`texture_advanced` reads `texture1` with `sampler0` or `sampler1`, and the GLSL given to CafeGLSL has one sampler per texture+sampler pair,
so the `.gsh` had four pairs for the three slots the render driver declares and binds. The sampler binding check added during the review of
#3 turned that into an error; before it, palette, YUV and NV textures were silently bound wrong. `build_shaders_wiiu.sh` now builds from a
temporary copy of the HLSL where texture `i` only uses sampler `i` (slot `i` already holds the right sampler), and fails on any other pairs.
The HLSL shared with the other backends is not changed.

**B8G8R8A8 render targets had red and blue exchanged.** The driver reported them as unsupported, but SDL only checks that on debug devices:
the render driver creates such targets (an `ARGB8888` target texture ends up as one). The color buffer was set up as plain `R8_G8_B8_A8`.
Now `CB_COLOR_INFO.COMP_SWAP` is set to `SWAP_ALT` for these formats. `GX2ClearColor` ignores that field, so the clear color is swapped by
hand. The formats are now reported as supported color targets, which SDL_gpu requires for `B8G8R8A8_UNORM`.

Tested on a Wii U: `gpu_suite` 156 results, 0 failed (10 new BGRA tests); palette, IYUV, YV12, NV12 and NV21 textures and an `ARGB8888`
render target shown on screen through the render driver. Cemu ignores `COMP_SWAP`, so the BGRA tests are meaningful on hardware only.
Not tested: the HOME menu inside a render pass with a BGRA target.
