# Getting started (for developers)

> Built with supervised AI and manual testing on a real Wii U. See the [README](../README.md#sdl3-for-the-wii-u-on-top-of-gx2).

How to write and build a Wii U app with SDL3 using this project. If you only want to run apps, read [INSTALL.md](INSTALL.md).
What works and what does not is in [COMPATIBILITY.md](COMPATIBILITY.md): **read its "Not implemented" section before porting a game.**

## 1. Choose: module or static library

| | **Module** (`sdl3.wms`) | **Static** (`wiiu-sdl3-gx2` portlib) |
|---|---|---|
| SDL lives… | in a module installed once on the SD card | inside your app |
| Hello world size | ~56 KB | ~608 KB |
| End user must install | `sdl3.wms`, then restart Aroma | nothing |
| Runs in Cemu | no | yes |
| You link | `libSDL3_module.a` (small stubs) | `libSDL3.a` (SDL + the GPU driver) |
| SDL version | fixed by the installed module (3.4.19, ABI 1) | fixed by the library you built with |

Both expose the **same SDL3 API**: your source code does not change. Start with the static library if you want to test in Cemu or
want a self-contained `.wuhb`.

## 2. Get the SDK

There are no release packages yet; build them from this repository. **Linux is the only host that has been used.**

### Requirements

- [devkitPro](https://devkitpro.org/) with **devkitPPC** and **wut** (the Wii U library; tested with 1.9.2). `DEVKITPRO` must point at it.
- **WUMS** (the library that builds Aroma modules), only if you will build the module: the next step installs it.
- `git`, `curl`, `tar` with xz support, and `sha256sum` (for the download script).
- CMake 3.20 or newer.
- For shaders only: `glslangValidator`, `spirv-val`, `spirv-dis`, SPIRV-Cross and CafeGLSL (see [SHADERS.md](SHADERS.md)).

The scripts in `tools/` read `$HOME/devkitpro` by default (`tools/wiiu-env.sh`); adjust that file if yours is elsewhere.

### Get the sources

```sh
git clone https://github.com/N3koSempai/wiiu-sdl3-gx2.git
cd wiiu-sdl3-gx2

tools/fetch-externals.sh      # SDL, WUMS and CafeGLSL, pinned to the exact versions this project was tested with (into external/)
tools/install-wums.sh         # only to build the module: builds WUMS and installs it into $DEVKITPRO/wums
```

`fetch-externals.sh` can be run again safely: what is already at the right version is left alone and nothing is overwritten. Add `--examples` to
also fetch the public SDL_gpu examples. `install-wums.sh` also patches a trap in WUMS's build rules: on Debian/Ubuntu `/bin/sh` is `dash`, whose `printf`
does not understand `\x`, so modules would be built without any error and silently ignored by Aroma.

### Build

Everything below, plus the static checks, in one go (this is also what the continuous integration runs):

```sh
tools/ci-build.sh        # fetch, WUMS (only if missing), SDL, static package, module, import library, test apps, shader tests
```

Or step by step:

```sh
tools/build-sdl.sh                  # SDL 3.4.19 for the Wii U (with SDL's "gpu" renderer on) -> workspace/sdl_build/

# Static library (portlib)
tools/build-portlib.sh              # -> workspace/portlib/wiiu-sdl3-gx2-1.0.3-1.tar.gz  (and a ready-to-use staging directory)

# Module + import library
tools/isolate-sdl.sh                # SDL's global state, kept apart so the module can reset it for every app
tools/wiiu-make.sh -C src/module    # -> src/module/sdl3.wms
tools/gen-sdl3-import.sh            # -> workspace/sdl3_import/libSDL3_module.a
```

**Installing the static package.** It lays files out for `/opt/devkitpro/portlibs/wiiu` and **replaces the stock `wiiu-sdl3` library**
(same file names, with SDL_gpu added). Back up the old `libSDL3.a` first, or leave your installation alone and point CMake at the staging
directory with `-DCMAKE_PREFIX_PATH=<project>/workspace/portlib/stage/opt/devkitpro/portlibs/wiiu`. The `PKGBUILD` in
`packaging/wiiu-sdl3-gx2` builds the same package with `makepkg` (tested in the official `devkitpro/devkitppc` image: it builds, `pacman -U` installs it, an app then
compiles against it with `find_package(SDL3)` and no extra paths, and it uninstalls cleanly). It has not been submitted to any package repository.

## 3. A first app

`examples/portlib_test` is a complete, ordinary SDL3 program (no GX2, no ProcUI, no Wii U calls at all); the code below is the same
idea, shortened. It clears the window with `SDL_gpu`. The GPU driver is named `"gx2"`; passing `NULL` as the name also works.

```c
#include <SDL3/SDL.h>

int main(int argc, char **argv)
{
    if (!SDL_Init(SDL_INIT_VIDEO)) { return 1; }
    SDL_GPUDevice *dev = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_PRIVATE, false, "gx2");
    SDL_Window *win = SDL_CreateWindow("hello", 1280, 720, 0);
    SDL_ClaimWindowForGPUDevice(dev, win);

    for (int frame = 0; frame < 300; frame++) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) { /* SDL_EVENT_QUIT arrives when the system asks the app to close */ }
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(dev);
        SDL_GPUTexture *tex = NULL;
        if (SDL_WaitAndAcquireGPUSwapchainTexture(cb, win, &tex, NULL, NULL) && tex) {
            SDL_GPUColorTargetInfo ct = { .texture = tex, .load_op = SDL_GPU_LOADOP_CLEAR, .store_op = SDL_GPU_STOREOP_STORE,
                                          .clear_color = { 1.0f, 0.0f, 0.0f, 1.0f } };
            SDL_EndGPURenderPass(SDL_BeginGPURenderPass(cb, &ct, 1, NULL));
        }
        SDL_SubmitGPUCommandBuffer(cb);
    }

    SDL_ReleaseWindowFromGPUDevice(dev, win);
    SDL_DestroyGPUDevice(dev);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;       /* returning from main is the normal way out */
}
```

**Leaving the app.** Just return from `main()`. SDL starts the Wii U's process manager (ProcUI) for you, answers the HOME button and the
"close" request, and sends `SDL_EVENT_QUIT`; when `main` returns it hands control back to the Wii U menu. Do not call `ProcUI*`
yourself unless you really need to: if your app already runs ProcUI, SDL notices and leaves it alone.

### CMake

```cmake
cmake_minimum_required(VERSION 3.20)
project(myapp C)

find_package(SDL3 REQUIRED CONFIG)
add_executable(myapp src/main.c)

option(USE_SDL3_MODULE "Use the SDL3 module instead of the static library" OFF)
if(USE_SDL3_MODULE)
  set(SDL3_MODULE_LIB "" CACHE FILEPATH "libSDL3_module.a")
  target_link_libraries(myapp PRIVATE SDL3::Headers ${SDL3_MODULE_LIB} m)   # headers only: SDL is in the module
else()
  target_link_libraries(myapp PRIVATE SDL3::SDL3)                           # SDL + the GPU driver
endif()

wut_create_rpx(myapp)
wut_create_wuhb(myapp NAME "My app")        # -> myapp.wuhb
```

Configure with devkitPro's CMake (`powerpc-eabi-cmake`, or `tools/wiiu-cmake.sh` in this repository, which also sets the platform that
devkitPro's toolchain file needs). Both variants build from outside the repository (`examples/portlib_test` is exactly this), and both were run on a console (module build: 56 KB; static build: 608 KB).

## 4. Windows, the TV and the GamePad

The Wii U has two screens. **A normal window is shown on the TV only**, and **the GamePad's touch screen only reaches a window that is
shown on the GamePad.** Choose the screen **before** creating the window:

```c
SDL_SetHint("SDL_WIIU_WINDOW_TARGET", "both");     /* "tv" (default), "gamepad" or "both" */
SDL_Window *win = SDL_CreateWindow("game", 1280, 720, 0);
```

The same can be set per window with the creation property `"SDL.window.create.wiiu.target"` (a string with the same values).
**These two names are defined in an internal header of the Wii U port, not in `SDL3/SDL_hints.h`**, so write them out as strings.
A second window created with `SDL_CreateWindow` is placed on the other screen if one is free; at most two windows exist (TV and GamePad).

Other notes: the TV mode (480p / 720p / 1080p) is whatever the console is set to; `SDL_GetDisplays` reports two displays, one per screen.

## 5. Shaders (SDL_gpu)

The console's GPU does not take SPIR-V or text shaders; it takes `.gsh` binaries. Convert your shaders **at build time, on the PC**:

```sh
tools/wiiu-shaderc -vs my.vert -fs my.frag -o my.gsh        # GLSL, HLSL or SPIR-V
```

A `.gsh` holds **one vertex + one fragment shader**. At run time you create the device with `SDL_GPU_SHADERFORMAT_PRIVATE`, read the
file, and create **two** `SDL_GPUShader`s from the **same bytes**, one per stage:

```c
size_t size;
void *gsh = SDL_LoadFile("fs:/vol/external01/wiiu/apps/myapp/my.gsh", &size);   /* data files live on the SD card */

SDL_GPUShaderCreateInfo info = { .code = gsh, .code_size = size, .entrypoint = "main",
                                 .format = SDL_GPU_SHADERFORMAT_PRIVATE,
                                 .num_samplers = 0, .num_uniform_buffers = 1 };
info.stage = SDL_GPU_SHADERSTAGE_VERTEX;    SDL_GPUShader *vs = SDL_CreateGPUShader(dev, &info);
info.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;  SDL_GPUShader *fs = SDL_CreateGPUShader(dev, &info);
```

Your code that targets other platforms keeps its SPIR-V / DXIL / MSL paths; add a branch for `SDL_GetGPUShaderFormats(dev) & SDL_GPU_SHADERFORMAT_PRIVATE`.
The rules shaders must follow (binding sets, what `wiiu-shaderc` rejects: compute, storage images, ...) are in [SHADERS.md](SHADERS.md).

## 6. Files, audio and input

- **SD card:** use full paths starting with `fs:/vol/external01/` (`SDL_GetBasePath()` returns that). Relative paths also work.
  Reading files bundled inside the `.wuhb` has **not** been tested; keep data files on the SD card for now.
  USB drives appear under other `fs:/vol/…` names.
- **Audio:** the usual `SDL_OpenAudioDeviceStream`; the device is stereo at 48 kHz and SDL converts whatever you ask for.
- **Input:** the GamePad is one joystick (`SDL_GetJoysticks`), with SDL's gamepad mapping. Touch arrives as `SDL_EVENT_FINGER_*`
  (see section 4). `SDL_RumbleJoystick` is accepted.
- **Threads, mutexes, semaphores, timers:** as on any platform. The main thread runs on CPU core 1; the CPU has three cores.
- **Byte order:** the Wii U CPU is **big-endian**. Binary files and network data written for little-endian machines must be converted.

## 7. Run it

Copy `myapp.wuhb` to `sd:/wiiu/apps/` and start it from the Aroma menu. With the module variant, `sdl3.wms` must be installed
([INSTALL.md](INSTALL.md)). In Cemu, only the static variant runs, and Cemu differs from the console in several ways
(see [COMPATIBILITY.md](COMPATIBILITY.md#6-platform-notes)): trust the console.

## 8. Common problems

| Symptom | Cause | Fix |
|---|---|---|
| Touch never arrives | The window is only on the TV. | Set `SDL_WIIU_WINDOW_TARGET` to `both` or `gamepad` before creating the window. |
| Uniforms are all zero on the console but fine in Cemu | The `.gsh` was not made with `wiiu-shaderc` (which always compiles uniforms in "block" mode, the only mode the driver sets up). | Convert with `wiiu-shaderc`; follow the binding rules in [SHADERS.md](SHADERS.md). |
| Uniforms are wrong or missing in Cemu (or Cemu closes) but fine on the console | Cemu does not emulate the driver's default uniform-cache invalidation (once per ring region). | For Cemu builds only, call `SDL_SetHint("SDL_GPU_GX2_UBO_INVALIDATE", "perpush")` before `SDL_Init`. It invalidates on every push: correct, but slower, so do not ship it. See [COMPATIBILITY.md](COMPATIBILITY.md). |
| `SDL_gpu/GX2: not supported: …` | The feature does not exist on this GPU or is not implemented. | See the "Not implemented" section of [COMPATIBILITY.md](COMPATIBILITY.md). |
| Hang inside `SDL_OpenAudioDeviceStream` (module only) | Your app does not import `sndcore2` (the Wii U audio library) and you are not using the import library. | Link the import library (it adds the import itself), or reference one `sndcore2` function from your code. |
| "Out of memory" creating a device | The GPU driver keeps a 24 MiB uniform ring buffer in the app heap. | Free memory elsewhere, or lower it with the `SDL_GPU_GX2_UBO_RING_KB` hint (see [COMPATIBILITY.md](COMPATIBILITY.md)). |
