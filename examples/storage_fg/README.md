# storage_fg

A diagnostic app for the GX2 backend of SDL_gpu on Wii U. It draws with read-only storage buffers, goes through the HOME
menu at different points of a frame, and reads the render targets back to check them.

| Case | What it does | Expected |
|---|---|---|
| C1 | Clear at the start of a render pass, then draw | 8/8 |
| C2 | HOME between two render passes | 8/8 |
| C3a | HOME inside a render pass, render target in MEM2 | 8/8 |
| C3b | The same with the target in MEM1 (the default) | 0/8: the half drawn before HOME is lost with MEM1 |
| C4 | HOME inside a pass that draws to the swapchain | by eye: only the lower block of bars |
| C5 | Like C3a with a vertex storage buffer (vertex pulling) | 2/2 |
| C6 | A declared storage buffer slot with nothing bound | 8/8 (black bars: it reads zeros) |
| C7 | The same with a storage texture, after a draw that bound one | 8+8/8 |
| C8 | HOME inside a pass with two color targets and a depth buffer, in MEM2 (also run without HOME first, as a control) | 4/4 |
| C9 | C8 without the depth buffer | 4/4 |
| C10 | HOME inside a pass with a custom viewport and scissor that partly overlap (also run without HOME first) | 5/5 |

The `n/8` of C3 counts the matching bars of the half drawn after HOME; the half drawn before it must match too (all of
it in C3a, none in C3b).

**Hardware only.** Cemu does not execute a buffer fetch and has no HOME menu to test.

## Build

It needs an SDL build with the GX2 storage support (the branch of the pull request to dborth/SDL):

```sh
tools/wiiu-cmake.sh -S <sdl source> -B <sdl build> -DCMAKE_BUILD_TYPE=Release -DSDL_STATIC=ON -DSDL_SHARED=OFF
cmake --build <sdl build>

tools/wiiu-cmake.sh -S examples/storage_fg -B build-storage_fg -DSDL_SRC=<sdl source> -DSDL_BLD=<sdl build>
cmake --build build-storage_fg
```

The shaders are the pregenerated ones of [`../storage_read`](../storage_read), and `src/mrt_gsh.h` from the GPU suite of
the SDL tree.

## Run

Copy `storage_fg.wuhb` to `sd:/wiiu/apps/` and follow the screen. C1, C6, C7 and the C8 and C10 controls run by themselves; A goes on; `+` runs a case
that needs HOME inside a pass and `-` skips it. After HOME, close the menu and **return to the app** (do not close it).

Every step is appended to `sd:/storage_fg.txt` before it runs, so a hang shows how far it got.
