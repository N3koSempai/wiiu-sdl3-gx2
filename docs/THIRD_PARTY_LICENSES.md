# Third-party licenses

> Built with supervised AI and manual testing on a real Wii U. See the [README](../README.md#sdl3-for-the-wii-u-on-top-of-gx2).

What this project is built from, under which license, and what ends up inside what you distribute. **This is a record of what was checked in the
files of each dependency, not legal advice**; read the license texts before redistributing. The code written for this project is under the **zlib license** (see [`LICENSE`](../LICENSE)).

## What each deliverable contains

| Deliverable | Contains | License obligations to keep in mind |
|---|---|---|
| `sdl3.wms` (the module) | SDL (zlib) · our SDL_gpu driver (zlib) · `libwums` from WiiUModuleSystem (**LGPL-3.0**) · `libwut` | The LGPL applies to the part of the module made from `libwums`: the corresponding source and the means to relink must be available. The sources and build scripts are in this repository; **a release must still include the license text and state how to obtain the source and relink.** |
| `libSDL3_module.a` (import library) | Small stubs and a resolver (zlib); references `libwut` stubs | Nothing third-party except wut's headers. |
| `wiiu-sdl3-gx2` (static package) | SDL (zlib) + our driver | App authors then also link `libwut` and newlib. |
| An app built with any of the above | `libwut`, newlib, `libgcc` | See the devkitPro entries below. |
| `wiiu-shaderc` and its inputs | Our script; it **calls** glslang, SPIRV-Cross and CafeGLSL, none of them is bundled | Each tool keeps its license; nothing is redistributed. |

## Dependencies

The sources are **not** part of this repository. `tools/fetch-externals.sh` downloads SDL, WiiUModuleSystem and CafeGLSL (and, optionally, SDL_gpu_examples) at the exact
commits or release hashes this project was tested with (they are written at the top of that script).

| Dependency | License (as found) | Where it was checked | Notes |
|---|---|---|---|
| **SDL 3.4.19**, branch `wut-port` of [dborth/SDL](https://github.com/dborth/SDL), unmodified | zlib | `external/SDL/LICENSE.txt` | Kept under `external/SDL`, not modified. SDL's own policy forbids generative-AI contributions: nothing from this repository is sent to SDL. |
| **WiiUModuleSystem** (`libwums`, headers `wums.h`) | **LGPL-3.0** | `external/WiiUModuleSystem/LICENSE` (GNU LGPL, version 3, 29 June 2007) | Linked **into** `sdl3.wms` (`-lwums`). See the table above. |
| **WUMSLoader** (part of Aroma) | GPL (text in the repository) | `external/WUMSLoader/LICENSE` | Used only for reading and understanding how modules load. **Nothing from it is linked into or shipped with this project.** |
| **wut** (`libwut`, headers) | not verified here | devkitPro's `wut`; only the *tools* package carries a license file in the local install (GPL-2.0, `wut-tools`) | **To do:** read the license of the `libwut` library itself in the wut repository and record it. Every app and the module link it. |
| **devkitPPC / newlib / libgcc** | see devkitPro's own license files (**not reviewed here**) | devkitPro's `licenses/` folder | Not redistributed by this project. |
| **CafeGLSL** ([Exzap/CafeGLSL](https://github.com/Exzap/CafeGLSL)), a Mesa fork | mixed: mostly MIT, with other permissive licenses for some Mesa components | `external/CafeGLSL/licenses/` and `docs/license.rst` list MIT, SGI-B-2.0, Apache-2.0, BSL-1.0 among others | A tool used on the PC; not bundled. The earlier project note said "MIT" for its release; the folder shows it is a **mixture**, so check before redistributing its binaries. |
| **SPIRV-Cross** | Apache-2.0 | `copyright` file of the Ubuntu package that was used (2021 version) | A PC tool, not bundled. (An early note in this project said zlib; that was wrong.) |
| **glslang** | BSD-3-Clause (some files MIT / Apache-2.0) | Ubuntu package `glslang-tools` 15.1.0 | A PC tool, not bundled. |
| **SDL_gpu_examples** ([TheSpydog](https://github.com/TheSpydog/SDL_gpu_examples)) | zlib, © 2024 Caleb Cornett | `external/SDL_gpu_examples/LICENSE` | Used to test the driver. **One file is adapted and kept here:** `examples/gpu_examples/src/Common.c`, marked as an altered version and carrying the original notice. The rest of the sources are not copied. |
| **Aroma** (environment, modules) | per the wiiu-env project | n/a | Users install it themselves; not distributed here. |
| **Cemu** | believed to be MPL-2.0 (**not verified here**) | – | Used on the PC for early development only. |

## Not used, on purpose

- **AddrLib** (the Nintendo SDK's surface library): not redistributable; the project computes tiling on its own where it needs to.
- No game, firmware, key or console dump is part of this repository.

## Things to finish before a first release

1. *(done)* The project's license is zlib. Optionally add a short `SPDX-License-Identifier: Zlib` line to the headers of `src/`.
2. Read `libwut`'s license and fill the row above.
3. Decide how a release of `sdl3.wms` states the LGPL (license text, offer or link to the source and to the build instructions).
4. Check Cemu's license row if Cemu-related scripts are published.
