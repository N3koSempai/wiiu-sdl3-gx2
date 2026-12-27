# Contributing

> Built with supervised AI and manual testing on a real Wii U. See the [README](README.md#sdl3-for-the-wii-u-on-top-of-gx2).

Thank you for looking. The most valuable contribution right now is **a report from a console**: something that was never tested and
now is, working or not. See [what is untested](docs/COMPATIBILITY.md#8-not-tested-yet-summary). Code and documentation fixes are welcome too.

## How the project works

- The code was written mostly by AI under supervision; **every claim of "works" must come from a person running it on a physical Wii U.**
  When you add something, say how it was tested (console, Cemu, or only compiled).
- **Do not edit `external/SDL`.** It is the `wut-port` branch of SDL (plus, until they are merged, fixes pinned from our fork). The GPU driver lives in SDL itself (`src/gpu/gx2`):
  changes to it go upstream as a pull request to [dborth/SDL](https://github.com/dborth/SDL) (`wut-port`), and then `SDL_SHA` in
  `tools/fetch-externals.sh` is bumped here. Everything the module needs to change in SDL's behaviour is done when linking (see
  `tools/isolate-object.sh`).
- **Do not send code from this repository to the official SDL (libsdl-org/SDL).** The GX2 backend went only to the `wut-port` fork, at its maintainer's invitation. SDL's own policy (`external/SDL/CLAUDE.md`) forbids contributions written with
  generative AI; much of this code was.
- Messages the code shows or returns (`OSFatal`, `SDL_SetError`, logs) are in **English**, without accents. Documentation is in English;
  the working notes in `docs/notes-es/` are in Spanish and are kept as a record.
- One small change, one test, one commit with a clear message.
- **Licensing of contributions.** The project is under the zlib license ([LICENSE](LICENSE)); by contributing you agree your change is released under it.
  Code you copy from elsewhere must be compatible with zlib and keep its own notice (see `examples/gpu_examples/src/Common.c` for how).

## Layout

| Path | What it is |
|---|---|
| `src/module/` | The Aroma module: `main.c`, the generated export list, and `import/` (the import library's resolver and stubs). |
| `tools/` | Build scripts and the shader tool. `tools/wiiu-env.sh` sets up the toolchain environment. |
| `examples/` | Test and demo apps. `sdl3_module_tests` (m1–m5, s3–s5), `gpu_suite`, `gpu_examples`, `portlib_test`, early spikes (`h0_*`). |
| `tests/` | `shaders/run_tests.sh` and the benchmarks. |
| `packaging/` | The `PKGBUILD` of the static package. |
| `external/` | SDL, WUMSLoader, WiiUModuleSystem, CafeGLSL, SDL_gpu_examples (sources used for building and reference). |
| `workspace/` | Build output and SD-card staging (ignored by git). |

## Building

See [docs/GETTING_STARTED.md](docs/GETTING_STARTED.md#2-get-the-sdk). In short: `tools/fetch-externals.sh` (downloads SDL, WUMS and CafeGLSL at the tested
versions) and `tools/install-wums.sh` (module only), then `tools/build-sdl.sh`, then `tools/build-portlib.sh` (static) and/or
`tools/isolate-sdl.sh` + `tools/wiiu-make.sh -C src/module` + `tools/gen-sdl3-import.sh` (module).

## Continuous integration

Every push and pull request is built by GitHub Actions in the official `devkitpro/devkitppc` image ([`.github/workflows/build.yml`](.github/workflows/build.yml)).
The workflow only calls [`tools/ci-build.sh`](tools/ci-build.sh), which you can run yourself. It checks that everything compiles and links, that the exported-function
list is up to date, that the module and the static package carry no diagnostic symbols or local paths, and that the shader tool tests pass.
**It cannot run anything on a Wii U**, so a green build is never a substitute for the console tests below, and the build products it keeps are not releases.

## Testing on a console

Copy the `.wuhb` of the app to `sd:/wiiu/apps/`; if the module changed, copy `sdl3.wms` to `sd:/wiiu/environments/aroma/modules/` and restart into Aroma.
The test apps write a log to `sd:/sdl3_trace.txt`, and `m5` writes `sd:/sdl3_m5_report.txt`; attach them to a report.

| App | What it checks |
|---|---|
| `m1`–`m4` | The module: no video, `SDL_Init(VIDEO)`, the 2D renderer, SDL_gpu. They must return to the Wii U menu. |
| `m5` / `s5` | Threads, files, audio, GamePad, touch: through the module, and the same code with SDL built in. Compare the two. |
| `s3`, `s4` | The renderer and SDL_gpu with SDL built in (the control for `m3`, `m4`). |
| `gpu_suite` | 68 self-checking SDL_gpu tests. |
| `gpu_examples` | The 35 public SDL_gpu examples, one after another. |

**Useful question when something fails only in the module:** *what is different when this code lives in a module and not in the app?* Both
real bugs found in the module so far (the hang on exit and the hang opening audio) had that answer: which heap memory comes from, and how system libraries are loaded.

## Rules for the module (read before changing it)

A faulty `sdl3.wms` can leave a console on a black screen **while Aroma is starting**, and the SD card then has to be fixed on a computer. How the module works, and the bugs behind these rules, is explained in [docs/MODULE_INTERNALS.md](docs/MODULE_INTERNALS.md).

1. **Never use `--wrap` on libc-wide functions** (`malloc`, `memalign`, `free`…): it also redirects the module's own use of them. Rename symbols
   only inside SDL's and the driver's objects (`tools/isolate-object.sh`).
2. **Never `--wrap` a variable.** In wut, `MEMAllocFromDefaultHeapEx` and `MEMFreeToDefaultHeap` are *function-pointer variables*, not functions.
   `tools/check-module-wraps.sh` fails a build that does; run it on every diagnostic module before it goes to an SD card.
3. Keep a known-good `sdl3.wms` and do not overwrite it with an experimental build.
4. `make DIAG=1` builds a diagnostic module that writes traces to the SD card. Delete `src/module/build/main.o` when you switch between DIAG and normal builds.
5. State that must not survive from one app to the next (SDL's `.bss`, the heap pointers, the `atexit` list) is reset in `WUMS_APPLICATION_STARTS`.

## Good first tasks

| Task | Needs a console? |
|---|---|
| Run `m5` with a USB keyboard and mouse and report the result | yes |
| Test networking, the system keyboard (`SDL_StartTextInput`), `SDL_MAIN_USE_CALLBACKS`, a Pro Controller or Wii Remote | yes |
| Check that files bundled inside a `.wuhb` can be read | yes |
| Compare, on the console, shaders converted from HLSL against the SPIR-V ones | yes |
| Port a small SDL3 game or demo and write down everything that broke | yes |
| Write an install script for the shader tools (glslang, SPIRV-Cross, CafeGLSL) | no |
| Offer `packaging/wiiu-sdl3-gx2/PKGBUILD` to a package repository (it already builds, installs and uninstalls with `makepkg` / `pacman` in the official devkitPro image) | no |
| Package the module and the import library as a release archive | no |
| Add continuous integration that builds everything | no |
| Ask the WiiUModuleSystem authors which license is intended for modules built with it (their repository says LGPL, some headers say GPL or MIT), and record the answer in `docs/THIRD_PARTY_LICENSES.md` | no (an issue upstream) |
| Translate the Spanish working notes in `docs/notes-es/` to English | no |
| Cheap driver speedups: reuse unchanged uniforms (P-1) — see `docs/notes-es/POST_MVP.md` | for testing |

## Reporting a problem

Say what you ran, what you expected, what happened, the module version and your Aroma version, and attach `sdl3_trace.txt`. If the console
hangs, the **last line of the trace** is the most useful thing you can send.
