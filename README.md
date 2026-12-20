# SDL3 for the Wii U, on top of GX2

[![build](https://github.com/N3koSempai/wiiu-sdl3-gx2/actions/workflows/build.yml/badge.svg)](https://github.com/N3koSempai/wiiu-sdl3-gx2/actions/workflows/build.yml)
*The badge only says the code compiles and the static checks pass. It says nothing about the console: see [Status](#status).*

> **How this project was made.** This project was made with **supervised AI and manual testing on a real Wii U**.
> Approximate share of the work, as estimated by the maintainer:
>
> | Model | Role | Share |
> |---|---|---|
> | Claude Sonnet 5.5 | planning and development | 60 % |
> | Claude Opus 5.5 | resolving blocking problems | 25 % |
> | DeepSeek V4 Flash | searching for references | 5 % |
> | a local model ("tiel code") | creating the workspace | 10 % |
>
> The AI wrote and debugged the code; every result that says "verified on hardware" was checked by a person on a physical console.
> Anything not marked that way has **not** been run on a console. See [Status](#status) and [docs/COMPATIBILITY.md](docs/COMPATIBILITY.md).

## What is this for?

**It lets you write modern, shader-based games and tools for the Wii U the way you write them for a PC: with SDL3, without learning GX2.**

SDL3 is the library under a large part of today's indie games and cross-platform tools. The Wii U already had a port of it, but that port could only draw with SDL's
simple 2D renderer. SDL's modern GPU API (`SDL_gpu`: shaders, 3D, depth buffers, render-to-texture, instancing) had **no backend** on the Wii U. So anything beyond 2D meant writing
straight against **GX2**, the console's low-level graphics API, which only exists on the Wii U and shares nothing with the other platforms.

This project fills that gap. It is **not a modified SDL**: SDL is the existing Wii U port, untouched. What it adds around it is what was missing:

1. **A GPU backend** that translates SDL_gpu to GX2. It is separate code, linked from outside SDL.
2. **A shader tool** that turns GLSL, HLSL or SPIR-V shaders into the binaries the Wii U GPU runs.
3. **A way to ship it**: as an Aroma module, installed once on the SD card and shared by every app (so each app is about 60 KB), or as an ordinary static library.

### What that makes possible

- **Porting SDL3 games and tools to the Wii U while keeping their SDL code.** Windows, input, audio, files and rendering stay as they are; what you convert are the shaders (the tool does it)
  and anything that needs features this GPU does not have (see below).
- **New 3D homebrew from an ordinary SDL3 program:** textures, depth and stencil, instancing, render targets, mipmaps and blits, on the TV and on the GamePad.
- **The whole console through one API:** GamePad buttons, sticks, touch screen and rumble, audio, the SD card and threads.
- **A starting point for frameworks and engines that target SDL3.** None has been tried yet.

It is not only a promise: 24 of the 35 public SDL_gpu examples run on a real Wii U without driver errors, and the only change to them is how they create the device and load their shaders.

### What it does not do

It is **not** an OpenGL, GLES or Vulkan layer, so software that needs one of those must be ported to SDL's own APIs first. The Wii U's GPU has no compute shaders, storage buffers or indirect draws, and
MSAA is not implemented. **No real third-party game has been ported yet**; only test apps and the public examples have run. The honest, complete list is in [Status](#status) and
[docs/COMPATIBILITY.md](docs/COMPATIBILITY.md).

## What is in the box

| Piece | What it is |
|---|---|
| **SDL 3.4.19** | The [`wut-port`](https://github.com/dborth/SDL/tree/wut-port) branch of SDL, **unmodified**: video through GX2, audio through AX, GamePad / touch / USB input, threads, files. |
| **SDL_gpu driver for GX2** (`src/gpu_gx2`) | Our own backend that translates SDL's GPU API (pipelines, render passes, textures, uniform buffers) to GX2. Linked from outside SDL. |
| **`wiiu-shaderc`** (`tools/wiiu-shaderc`) | Converts GLSL, HLSL or SPIR-V shaders to the `.gsh` binaries the Wii U GPU needs. |
| **The Aroma module** `sdl3.wms` | SDL3 as an Aroma module: installed once on the SD card, shared by every app. Apps are tiny (tens of KB) because SDL is not inside them. |
| **Import library** `libSDL3_module.a` | What an app links against to call the module. |
| **Static portlib** `wiiu-sdl3-gx2` | The same SDL + GPU driver as an ordinary static library for devkitPro, for apps that should not depend on the module, and for testing in Cemu. |

Two ways to ship an app:

| | Module (`sdl3.wms`) | Static library |
|---|---|---|
| App size | small (~60 KB for a hello world) | larger (~600 KB) |
| User must install | `sdl3.wms` once, then restart Aroma | nothing |
| Works in the Cemu emulator | **no** (Cemu does not load Aroma modules) | yes |
| SDL can be updated without rebuilding the app | yes, within the same ABI | no |

## Status

**Version 1.0.0.** Verified on one Wii U, with one set of test apps:

- SDL 2D renderer and the whole `SDL_gpu` path (textures, 3D, depth/stencil, instancing, render targets, mipmaps, blits).
- Threads, mutexes, semaphores, files on the SD card, audio output, GamePad buttons / sticks / D-pad, rumble, GamePad touch screen.
- Clean exit to the Wii U menu, several apps in a row, and a clear error message when the module is not installed.

**Not available** (the console has no such feature, or it is not implemented yet): compute shaders, storage buffers/textures, indirect
draws, MSAA, BC6H/BC7/ASTC textures, HDR, more than two windows. **Not tested yet**: USB keyboard and mouse, networking, SDL's
main-callbacks mode, several controllers. The full, honest list is in [docs/COMPATIBILITY.md](docs/COMPATIBILITY.md).

No real third-party game has been ported yet. The test apps cover the API well; a real game uses everything at once, and that is
where problems that are still unknown are most likely to appear.

## Documentation

| Document | For |
|---|---|
| [docs/INSTALL.md](docs/INSTALL.md) | Users: installing the module on the console. |
| [docs/GETTING_STARTED.md](docs/GETTING_STARTED.md) | Developers: building, a first app, windows, shaders, packaging. |
| [docs/COMPATIBILITY.md](docs/COMPATIBILITY.md) | What works, what does not, what is not implemented yet, and notes. |
| [docs/SHADERS.md](docs/SHADERS.md) | The shader tool and the rules shaders must follow. |
| [docs/MODULE_INTERNALS.md](docs/MODULE_INTERNALS.md) | How the Aroma module works, and the bugs that taught us how not to build one. |
| [docs/THIRD_PARTY_LICENSES.md](docs/THIRD_PARTY_LICENSES.md) | What the project is built from, and under which licenses. |
| [CONTRIBUTING.md](CONTRIBUTING.md) | Building, testing on hardware, conventions, small tasks to start with. |

The project's working notes (decisions, open questions, test results, the roadmap) are in [`docs/notes-es/`](docs/notes-es/). **They are in
Spanish** and are kept as a record; the documents listed above are the maintained, English documentation.

## Building from source (short version)

You need a Linux machine with devkitPro (devkitPPC, wut, WUMS). Details in [docs/GETTING_STARTED.md](docs/GETTING_STARTED.md).

```sh
tools/fetch-externals.sh      # SDL, WUMS, CafeGLSL at the tested versions -> external/
tools/install-wums.sh         # only for the module: builds and installs WUMS
tools/build-sdl.sh            # SDL 3.4.19 for the Wii U  -> workspace/sdl_build/libSDL3.a
tools/build-portlib.sh        # static package            -> workspace/portlib/wiiu-sdl3-gx2-1.0.0-1.tar.gz
tools/isolate-sdl.sh          # SDL's global state, ready for a module
tools/wiiu-make.sh -C src/module   # the Aroma module     -> src/module/sdl3.wms
tools/gen-sdl3-import.sh      # import library            -> workspace/sdl3_import/libSDL3_module.a
```

## License

The code written for this project is under the **zlib license** (the same as SDL): see [LICENSE](LICENSE). It lets you use it for any purpose,
including commercial apps, with no attribution required in your program, as long as you do not claim it as your own and you mark modified
source copies as such.

Third-party code keeps its own license, and one point matters if you use the module: **`sdl3.wms` incorporates WiiUModuleSystem code (GPL-3.0-or-later, LGPL-3.0 and MIT)
and this project conveys the compiled module under the GPL-3.0-or-later** (a cautious reading; the reasons and what a release must include are in
[docs/THIRD_PARTY_LICENSES.md](docs/THIRD_PARTY_LICENSES.md), and the texts are in [licenses/](licenses/)). The **static package and the import library contain none of that code**
and are zlib only, which is the simpler choice for a closed-source app. SDL itself (zlib) is included unmodified under `external/SDL`; CafeGLSL, the shader
compiler this project builds on, is a Mesa fork under a mix of permissive licenses.

## Credits

SDL (Sam Lantinga and contributors); the Wii U port of SDL3 by [dborth](https://github.com/dborth/SDL); [wut](https://github.com/devkitPro/wut)
and devkitPro; [Aroma](https://github.com/wiiu-env/Aroma), WUMSLoader and WiiUModuleSystem by Maschell and the wiiu-env team;
[CafeGLSL](https://github.com/Exzap/CafeGLSL) by Exzap; [SPIRV-Cross](https://github.com/KhronosGroup/SPIRV-Cross) and glslang by Khronos.
The Cemu emulator was used for early development.
