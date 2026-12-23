# Snake on the GX2 backend

SDL's public-domain `examples/demo/01-snake`, drawn through **SDL's `gpu` render driver**: every `SDL_Renderer` call goes through
`SDL_gpu` and this project's GX2 backend, **not** through the Wii U port's own 2D renderer. The program checks that the `gpu` driver
was really selected and stops otherwise. It is a test of the backend, not a typical port: the game itself does not need a GPU API.

Changes from the original: it forces `SDL_HINT_RENDER_DRIVER=gpu`, shows the window on the TV and the GamePad, **A restarts**
(HOME quits), logs go over UDP (port 4405, see `tools/dev-run.sh`), and the packed cell matrix is read as little-endian (the original
broke on the big-endian Wii U CPU).

## Build

```sh
tools/build-snake.sh
```

This runs `tools/enable-render-gpu.sh` if needed (it converts the render driver's shaders to `.gsh` and builds an SDL with that
driver; the normal build is not touched) and produces two files in `workspace/snake/`:

| File | For |
|---|---|
| `snake.wuhb` | a real Wii U (copy it to `wiiu/apps/` on the SD card) |
| `snake-cemu.wuhb` | Cemu. The same program with `SDL_GPU_GX2_UBO_INVALIDATE=perpush`, which Cemu needs |

## Controls

D-pad: steer. A: restart. HOME: quit. (Cemu: map a controller to the GamePad.)

## What you should see

A yellow head with a green body moving, and four blue food squares, letterboxed 4:3. **Up on the D-pad moves the snake up on the
screen.** If the picture is upside down, the SDL in use does not have the viewport fix (`SDL_GPU_GX2_FLIP_VIEWPORT`; see
`examples/gpu_orient` and `examples/rgpu_check`). Verified: the console build on a real Wii U, the Cemu build in Cemu 2.6.

## Prebuilt binary (for testing without compiling)

`prebuilt/snake.wuhb` is the console variant, ready to copy to `wiiu/apps/` on the SD card. It is a test binary, rebuilt only when the
driver changes, so check the version it was built from:

- SDL: fork branch `gx2-wiiu-bundle` (viewport fix, GPU render driver shaders, read-only storage), `SDL_RENDER_GPU=ON`
- SHA-256: `03faa5038f31162538acbf4c96cb4ad749304153f5a38a01733705a134f901c3`

To build it yourself with that branch: `SDL_RENDER_GPU=ON SDL_SRC=<sdl tree> SDL_BUILD=workspace/sdl_build_bundle tools/build-sdl.sh`, then
`tools/wiiu-cmake.sh -S examples/snake -B workspace/snake_b -DSDL_SRC=<sdl tree> -DSDL_BLD=$PWD/workspace/sdl_build_bundle`.
