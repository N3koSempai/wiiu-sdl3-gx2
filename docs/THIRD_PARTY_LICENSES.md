# Third-party licenses

> Built with supervised AI and manual testing on a real Wii U. See the [README](../README.md#sdl3-for-the-wii-u-on-top-of-gx2).

What this project is built from, under which license, and what ends up inside what you distribute. **This is a record of what was checked in the
files of each dependency, not legal advice**; read the license texts before redistributing. The code written for this project is under the
**zlib license** (see [`LICENSE`](../LICENSE)).

The sources of the dependencies are **not** part of this repository. `tools/fetch-externals.sh` downloads SDL, WiiUModuleSystem and CafeGLSL (and,
optionally, SDL_gpu_examples) at the exact commits or release hashes this project was tested with (they are written at the top of that script).

## The short version

| You distribute / use | License situation |
|---|---|
| **The static package** (`wiiu-sdl3-gx2`) and **the import library** (`libSDL3_module.a`) | **zlib only** (SDL + this project). They contain **no** WiiUModuleSystem code. This is the simplest choice for a closed-source app. |
| **The module** `sdl3.wms` | A **combined work**: it includes WiiUModuleSystem code under GPL-3.0-or-later, LGPL-3.0 and MIT. This project **conveys the module under the GPL-3.0-or-later** (cautious position, explained below). Ship [`licenses/sdl3.wms-NOTICE.txt`](../licenses/sdl3.wms-NOTICE.txt) and the two license texts in [`licenses/`](../licenses/) with it. |
| **An app built with the static package** | It links `libwut` (zlib) and newlib; nothing copyleft from this project. |
| **An app that calls the module** (through the import library) | See [Using the module from your own app](#using-the-module-from-your-own-app). |

## Why the module is treated as GPL-3.0-or-later

WiiUModuleSystem (WUMS) is **not** under one license. Its repository has an `LICENSE` file with the **LGPL-3.0**, but the individual files say otherwise.
Checked file by file at commit `2f0b030` (WUMS 0.3.6):

| WUMS file(s) | License in the file's header |
|---|---|
| `include/wums/defines/dynamic_linking_defines.h`, `export_defines.h`, `module_defines.h`, `relocation_defines.h` | **GPL-3.0-or-later**, © 2022 Maschell |
| `include/wums/common.h`, `exports.h`, `hooks.h`, `meta.h` | **MIT**, © 2014 Alex Chadwick, modified by Maschell 2018–2022 |
| `include/wums.h`, `wums/reent_internal.h`, `wums/wums_debug.h`, `libraries/libwums/*` (the code linked into the module: `crt`, `wums_reent`), `share/*` | no header; they fall under the repository's `LICENSE`: **LGPL-3.0** |

**All of these are used when building `sdl3.wms`**: the compiler's dependency list for the module includes the four GPL headers and the four MIT ones, and the
linker pulls `crt.o` and `wums_reent.o` out of `libwums`. Only `src/module/main.c` and the generated `src/module/exports_gen.c` (1269 uses of `WUMS_EXPORT_FUNCTION`)
include them. The macros in those headers expand into the module's own code (export tables, module metadata, hooks).

Whether including GPL headers makes the compiled module a work covered by the GPL is a legal question, and the upstream files are not consistent with each other
(an LGPL repository license; GPL and MIT headers). The cautious position taken here is to convey the **compiled module** under the **GPL-3.0-or-later**. That does not
change the source files of this project, which stay zlib (zlib is GPL-compatible).

If you need this settled (for example, to ship the module with proprietary software), ask the upstream authors at
[wiiu-env/WiiUModuleSystem](https://github.com/wiiu-env/WiiUModuleSystem) which license is intended for modules built with it, and take legal advice. The static package avoids the
question altogether.

### What a release of `sdl3.wms` must include (GPL-3.0 / LGPL-3.0 / MIT)

- [x] The **license texts**: [`licenses/GPL-3.0.txt`](../licenses/GPL-3.0.txt) and [`licenses/LGPL-3.0.txt`](../licenses/LGPL-3.0.txt) (verbatim copies from the upstream repositories).
- [x] **The notice** [`licenses/sdl3.wms-NOTICE.txt`](../licenses/sdl3.wms-NOTICE.txt): what is inside, under which license, and the MIT notice reproduced as that license requires.
- [x] **The corresponding source and how to rebuild or replace parts of the module**: this repository at the release tag plus the pinned sources of `tools/fetch-externals.sh`
  (steps in the notice). The module is a plain file that can be replaced on the SD card, so nothing blocks installing a modified one.
- [x] The module's own `WUMS_MODULE_LICENSE` metadata string says `GPL-3.0-or-later (SDL and the driver: zlib)`.
- [ ] **At release time:** put the three files above in the release archive.

## Using the module from your own app

The module exposes SDL's API (zlib) and your app calls it at run time through the import library. Whether *your app* becomes subject to the GPL because it calls a GPL module
is the old "dynamic linking" question. Two facts help: the interface is SDL's own API, and the stubs in the import library are zlib and contain no WUMS code. But this is not settled
here. **If your app is closed source, prefer the static package.** If your app is open source and GPL-compatible, there is no issue.

## Dependencies

| Dependency | License (as found) | Where it was checked | Notes |
|---|---|---|---|
| **SDL 3.4.19**, branch `wut-port` of [dborth/SDL](https://github.com/dborth/SDL), plus fixes in [N3koSempai/SDL](https://github.com/N3koSempai/SDL) not merged yet | zlib | `external/SDL/LICENSE.txt` | Kept under `external/SDL`, not modified by this repository's scripts. SDL's own policy forbids generative-AI contributions: nothing from this repository is sent to SDL. |
| **WiiUModuleSystem** (`libwums` and its headers) | **mixed**: LGPL-3.0 (repository license and library), GPL-3.0-or-later (4 headers), MIT (4 headers) | the file headers and `external/WiiUModuleSystem/LICENSE`, as in the tables above | Linked and included **only** in `sdl3.wms`. |
| **WUMSLoader** (part of Aroma) | GPL-3.0 | `external/WUMSLoader/LICENSE` | Used only to read and understand how modules load; **nothing from it is linked into or shipped with this project** (its license text is the source of `licenses/GPL-3.0.txt`). |
| **wut** (`libwut` and its headers, `libwhb`…) | **zlib**, Copyright (c) 2015-present devkitPro, wut Authors | `LICENSE.txt` of [devkitPro/wut](https://github.com/devkitPro/wut) at tag `v1.9.2` (the version used), and a scan of the whole repository for per-file notices | One license file for the whole repository; no third-party code with its own notice. The only other-licensed file is a CI helper script (LLVM's `clang-format-diff.py`, Apache-2.0 with LLVM exception) that is not part of the library. Linking it into apps or modules imposes nothing beyond zlib's. |
| **devkitPPC / newlib / libgcc** | see devkitPro's own license files (**not reviewed here**) | devkitPro's `licenses/` folder | Not redistributed by this project. |
| **CafeGLSL** ([Exzap/CafeGLSL](https://github.com/Exzap/CafeGLSL)), a Mesa fork | mixed: mostly MIT, with other permissive licenses for some Mesa components | `external/CafeGLSL/licenses/` and `docs/license.rst` list MIT, SGI-B-2.0, Apache-2.0, BSL-1.0 among others | A tool used on the PC; not bundled. An early project note said "MIT"; the folder shows a **mixture**, so check before redistributing its binaries. |
| **SPIRV-Cross** | Apache-2.0 | `copyright` file of the Ubuntu package that was used (2021 version) | A PC tool, not bundled. (An early note said zlib; that was wrong.) |
| **glslang** | BSD-3-Clause (some files MIT / Apache-2.0) | Ubuntu package `glslang-tools` 15.1.0 | A PC tool, not bundled. |
| **SDL_gpu_examples** ([TheSpydog](https://github.com/TheSpydog/SDL_gpu_examples)) | zlib, © 2024 Caleb Cornett | `external/SDL_gpu_examples/LICENSE` | Used to test the driver. **One file is adapted and kept here:** `examples/gpu_examples/src/Common.c`, marked as an altered version and carrying the original notice. The rest of the sources are not copied. |
| **Aroma** (environment, modules) | per the wiiu-env project | n/a | Users install it themselves; not distributed here. |
| **Cemu** | believed to be MPL-2.0 (**not verified here**) | – | Used on the PC for early development only. |

## Not used, on purpose

- **AddrLib** (the Nintendo SDK's surface library): not redistributable; the project computes tiling on its own where it needs to.
- No game, firmware, key or console dump is part of this repository.

## Open items before a first release

1. Put `licenses/*` in the release archive (see the checklist above).
2. Ask the upstream authors of WiiUModuleSystem which license is intended for modules, and record the answer here.
3. Review devkitPro's runtime-library license files (newlib, libgcc) and Cemu's license row if Cemu-related scripts are published.
4. Optionally add a short `SPDX-License-Identifier: Zlib` line to the headers of `src/`.
