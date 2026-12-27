# SDL3 for the Wii U, on top of GX2

[![build](https://github.com/N3koSempai/wiiu-sdl3-gx2/actions/workflows/build.yml/badge.svg)](https://github.com/N3koSempai/wiiu-sdl3-gx2/actions/workflows/build.yml)

**Write shader-based games and tools for the Wii U with SDL3, the same way you do on a PC, without learning GX2.**

The existing Wii U port of SDL3 only had the simple 2D renderer. This project adds a **GPU backend for `SDL_gpu`** (shaders, 3D, depth,
render targets, instancing), a **shader converter**, and an **Aroma module** so every app shares one copy of SDL.
The only changes to SDL are fixes on their way upstream.

> **Version 1.0.4** · tested on one real Wii U (Aroma beta-26) · no third-party game ported yet
>
> Made with supervised AI; every ✅ below was checked by a person on a physical console. [How it was made ↓](#how-this-project-was-made)

---

## What works

| | Meaning |
|---|---|
| ✅ | Works, verified on a real console |
| ⚠️ | Works, with a caveat |
| ❌ | Not possible on this hardware |
| 🚧 | Not implemented yet (could be) |
| ❔ | Not tested yet |

### Graphics

| Feature | Status | Notes |
|---|:---:|---|
| Window on the TV and the GamePad | ✅ | TV by default; up to 2 windows (one per screen) |
| SDL 2D renderer (`SDL_Renderer`) | ✅ | |
| `SDL_gpu`: pipelines, vertex/index buffers, instancing | ✅ | |
| `SDL_gpu`: textures 2D, 2D array, 3D, cube | ✅ | |
| `SDL_gpu`: depth, stencil, blending, MRT, render targets | ✅ | |
| `SDL_gpu`: mipmaps, blits, copy passes, readback | ✅ | |
| Compressed textures BC1–BC5 | ✅ | |
| Shaders (GLSL / HLSL / SPIR-V) | ⚠️ | converted ahead of time to `.gsh` with `wiiu-shaderc` |
| MSAA | 🚧 | runs at 1× |
| `SDL_gpu`: read-only storage buffers and textures | ⚠️ | vertex and fragment; storage buffers need the CafeGLSL `wiiu` fork to compile, see [docs/SHADERS.md](docs/SHADERS.md) |
| Compute shaders, writable storage buffers and textures | ⚠️ | hardware only; a kernel cannot read what it writes, no atomics; shaders need the CafeGLSL `wiiu` fork and `computec` ([limits](docs/COMPATIBILITY.md#compute)). Tested with SDL linked statically and through the module |
| Indirect draws and dispatches | ⚠️ | the CPU reads the arguments; if compute wrote them, the CPU waits for the GPU |
| Geometry / tessellation shaders | ❌ | not through `SDL_gpu`, which has no such stages; [GX2 has geometry shaders](docs/COMPATIBILITY.md#geometry-shaders) |
| BC6H, BC7, ASTC, cubemap arrays | ❌ | |
| HDR rendering (float render targets, tone mapped to SDR) | ✅ | `RGBA16F`, `RGBA32F`, `R11G11B10` |
| HDR output, more than 2 windows | ❌ | the console outputs SDR |
| OpenGL, GLES, Vulkan | ❌ | no such layer; use `SDL_Renderer` or `SDL_gpu` |

### System

| Feature | Status | Notes |
|---|:---:|---|
| Threads, mutexes, atomics, semaphores, timers | ✅ | |
| Files on the SD card | ✅ | relative paths work |
| Audio output | ✅ | 48 kHz stereo |
| GamePad buttons, sticks, D-pad | ✅ | |
| GamePad rumble | ✅ | |
| GamePad touch screen | ⚠️ | only on a window shown on the GamePad |
| Clean exit, several apps in a row, clear error if the module is missing | ✅ | |
| Audio recording | ❌ | not part of the SDL port |
| SDL3_image / ttf / mixer | ❌ | no Wii U builds; build them yourself |
| USB keyboard and mouse | ❔ | |
| Network | ❔ | |
| System on-screen keyboard | ❔ | |
| Pro Controller, Wii Remote, several controllers | ❔ | |
| `SDL_MAIN_USE_CALLBACKS` | ❔ | |
| Files bundled inside the `.wuhb` | ❔ | keep data on the SD card for now |

### Public `SDL_gpu_examples` on the console

| Result | Count |
|---|:---:|
| ✅ Run correctly | 24 / 35 |
| ⚠️ Run with the expected "not supported" warning (compute, storage, indirect) | 9 / 35 |
| ❌ Fail to start (storage textures, cubemap array) | 2 / 35 |
| Hang | 0 |

The only change to the examples is how they create the device and load their shaders. These results are from before the driver had compute and indirect draws; they have not been run again.

👉 **Full details, limits and per-example results:** [docs/COMPATIBILITY.md](docs/COMPATIBILITY.md)

---

## What is in the box

| Piece | Path | What it is |
|---|---|---|
| GPU backend | `external/SDL/src/gpu/gx2` | Translates `SDL_gpu` to GX2. Part of the `wut-port` branch of SDL (merged from [dborth/SDL#2](https://github.com/dborth/SDL/pull/2) and [#3](https://github.com/dborth/SDL/pull/3) and [#4](https://github.com/dborth/SDL/pull/4)). |
| Shader converter | `tools/wiiu-shaderc` | GLSL / HLSL / SPIR-V → `.gsh` for the Wii U GPU. |
| Aroma module | `sdl3.wms` | SDL3 installed once on the SD card, shared by every app. |
| Import library | `libSDL3_module.a` | What an app links to use the module. |
| Static library | `wiiu-sdl3-gx2` | SDL + GPU backend as a normal devkitPro portlib. |
| SDL 3.4.19 | `external/SDL` | The [`wut-port`](https://github.com/dborth/SDL/tree/wut-port) branch plus changes not merged yet (GPU render driver and BGRA render target fixes, more render target formats, MRT), pinned in [our fork](https://github.com/N3koSempai/SDL). |

### Module or static library?

| | Module (`sdl3.wms`) | Static library |
|---|:---:|:---:|
| App size (hello world) | ~60 KB | ~600 KB |
| User installs something | `sdl3.wms` once | nothing |
| Runs in Cemu | ❌ | ✅ |
| Update SDL without rebuilding the app | ✅ (same ABI) | ❌ |
| License of what you ship | GPL-3.0-or-later (module) | zlib only |

---

## Getting started

| I want to… | Read |
|---|---|
| Install the module on my console | [docs/INSTALL.md](docs/INSTALL.md) |
| Build my first app | [docs/GETTING_STARTED.md](docs/GETTING_STARTED.md) |
| Write or convert shaders | [docs/SHADERS.md](docs/SHADERS.md) |
| Know what works and what doesn't | [docs/COMPATIBILITY.md](docs/COMPATIBILITY.md) |
| Understand the Aroma module | [docs/MODULE_INTERNALS.md](docs/MODULE_INTERNALS.md) |
| Contribute or test on hardware | [CONTRIBUTING.md](CONTRIBUTING.md) |
| Check licenses | [docs/THIRD_PARTY_LICENSES.md](docs/THIRD_PARTY_LICENSES.md) |

Working notes (decisions, test results, roadmap) are in [`docs/notes-es/`](docs/notes-es/), **in Spanish**.

### Build from source

Linux with devkitPro (devkitPPC, wut, WUMS). Details in [docs/GETTING_STARTED.md](docs/GETTING_STARTED.md).

```sh
tools/fetch-externals.sh            # SDL, WUMS, CafeGLSL at the tested versions
tools/install-wums.sh               # module only: build and install WUMS
tools/build-sdl.sh                  # SDL 3.4.19          -> workspace/sdl_build/libSDL3.a
tools/build-portlib.sh              # static package      -> workspace/portlib/wiiu-sdl3-gx2-1.0.4-1.tar.gz
tools/isolate-sdl.sh                # prepare SDL's global state for a module
tools/wiiu-make.sh -C src/module    # Aroma module        -> src/module/sdl3.wms
tools/gen-sdl3-import.sh            # import library      -> workspace/sdl3_import/libSDL3_module.a
```

---

## License

| Part | License |
|---|---|
| This project's code | **zlib** ([LICENSE](LICENSE)), same as SDL |
| Static library, import library | zlib only |
| `sdl3.wms` module | **GPL-3.0-or-later**: it includes WiiUModuleSystem code (GPL-3.0-or-later, LGPL-3.0, MIT) |
| SDL (`external/SDL`) | zlib, with the fixes named above |
| CafeGLSL (shader compiler) | Mesa fork, mix of permissive licenses |

For a closed-source app, the static library is the simpler choice. Reasons and release requirements:
[docs/THIRD_PARTY_LICENSES.md](docs/THIRD_PARTY_LICENSES.md); license texts in [licenses/](licenses/).

---

## How this project was made

Supervised AI plus manual testing on a real Wii U. The AI wrote and debugged the code; anything marked "verified" was run by a person
on a physical console. Approximate share of the work, as estimated by the maintainer:

| Model | Role | Share |
|---|---|:---:|
| Claude Sonnet 5.5 | planning and development | 60 % |
| Claude Opus 5.5 | resolving blocking problems | 25 % |
| a local model ("tiel code") | creating the workspace | 10 % |
| DeepSeek V4 Flash | searching for references | 5 % |

The CI badge only means the code compiles and static checks pass; it says nothing about the console.

## Credits

SDL (Sam Lantinga and contributors) · Wii U port of SDL3 by [dborth](https://github.com/dborth/SDL) ·
[wut](https://github.com/devkitPro/wut) and devkitPro · [Aroma](https://github.com/wiiu-env/Aroma), WUMSLoader and WiiUModuleSystem by
Maschell and the wiiu-env team · [CafeGLSL](https://github.com/Exzap/CafeGLSL) by Exzap ·
[SPIRV-Cross](https://github.com/KhronosGroup/SPIRV-Cross) and glslang by Khronos · Cemu, used for early development.
