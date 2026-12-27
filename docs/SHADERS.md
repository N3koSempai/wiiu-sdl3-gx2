# Shaders: `wiiu-shaderc`

> Built with supervised AI and manual testing on a real Wii U. See the [README](../README.md#sdl3-for-the-wii-u-on-top-of-gx2).

The Wii U GPU runs **precompiled binaries** (`.gsh`, the GFD format that GX2 loads). Nothing in this project compiles shaders on the console.
`tools/wiiu-shaderc` converts a vertex + fragment pair to one `.gsh` on your PC with a single command. It always uses CafeGLSL's
**uniform "block" mode**, which is what the SDL_gpu driver sets up.

```sh
tools/wiiu-shaderc -vs my.vert -fs my.frag -o my.gsh              # GLSL
tools/wiiu-shaderc -vs my.vert.hlsl -fs my.frag.hlsl -o my.gsh    # HLSL
tools/wiiu-shaderc -vs a.vert.spv -fs b.frag.spv -o ab.gsh        # SPIR-V you already compiled
```

Options: `-e <entry>` (HLSL entry point, default `main`), `--keep <dir>` (keep the intermediate `.spv` and `.glsl`), `-q` (quiet), `-h`.

**Using the result in an app** (create two shaders from the same `.gsh` bytes, one per stage) is shown in
[GETTING_STARTED.md](GETTING_STARTED.md#5-shaders-sdl_gpu).

## The pipeline

`GLSL / HLSL` → glslang → **SPIR-V** → `spirv-val` → **check for unsupported features** → SPIRV-Cross (GLSL 330; for the vertex shader
with `--flip-vert-y --fixup-clipspace`) → CafeGLSL (`glslcompiler --uniform-mode block`) → **`.gsh`**.

If your shaders already exist as SPIR-V (for example from a build that targets Vulkan), pass the `.spv` files and the first stage is skipped.

## Shaders written for OpenGL / OpenGL ES

Shaders from an OpenGL program (`#version 100` to `330`, loose `uniform`s, `attribute`/`varying` or `in`/`out` without `layout()`) are
**translated automatically**: if both files have a `#version` below 450, `wiiu-shaderc` runs `tools/gl2sdlgpu.py` first (force it with
`--gl`). The translation, and what your application must then do, is printed:

| In the OpenGL shader | After translation | In your SDL_gpu code |
|---|---|---|
| `attribute` / `in` of the vertex shader | `layout(location = N) in`, N in declaration order (`--attrib name=N` forces one) | vertex attribute with that `location` |
| `varying` / `out` -> `in` | matching locations, paired by name | nothing |
| `gl_FragColor` or `out vec4` | output at location 0 | nothing |
| loose `uniform`s (not samplers) | **one std140 uniform block per stage**, in declaration order (vertex: set 1, fragment: set 3) | `SDL_PushGPUVertexUniformData` / `SDL_PushGPUFragmentUniformData`, slot 0, with the std140 layout (a `mat3` takes three 16-byte columns) |
| `uniform bool b` | an `int` in the block, read as `(b != 0)` | push `0` or `1` as a 32-bit integer |
| `uniform sampler2D` (and 3D, Cube, 2DArray) | set 2 (fragment) or set 0 (vertex), binding in declaration order | `SDL_BindGPUFragmentSamplers` at that binding |
| `texture2D`, `precision` lines | `texture`, removed | nothing |

Things the translation does **not** change:

- **`gl_FragCoord` has its origin at the top-left** in SDL_gpu, at the bottom-left in OpenGL. A shader that turns it into texture
  coordinates (`1.0 - uv.y`) must drop that flip. `wiiu-shaderc` prints a warning, even with `-q`, when a translated shader reads `gl_FragCoord`.
- Texture coordinates and the vertex shader's clip space follow SDL_gpu's conventions (NDC +Y up, texture origin top-left), as for any shader.
- A shader that already uses `layout()` is rejected with exit code 3: it is already in SDL_gpu style, give it `#version 450` and the
  `set`/`binding` convention.
- Features GX2 lacks are rejected as before (exit code 2).

Checked with the two shader pairs of SuperTux (OpenGL 3.3 with a run-time-length blur loop and `gl_FragCoord`, and the OpenGL ES 2.0
one), which compile unchanged; `tests/shaders` holds small examples of its own. `examples/supertux_probe` runs on the console the
same constructs (`gl_FragCoord`, a loop with a uniform trip count, `mat3`).

## Requirements

On the PC that builds your app:

| Tool | Needed for |
|---|---|
| `glslangValidator`, `spirv-val`, `spirv-dis` on the `PATH` | GLSL/HLSL → SPIR-V, validation, feature check |
| SPIRV-Cross (`spirv-cross` on the `PATH`, e.g. `apt install spirv-cross`, or set `SPIRVCROSS=`) | SPIR-V → GLSL 330 |
| CafeGLSL, built (`external/cafeglsl-release`, or set `GLSLCOMPILER=`) | GLSL → `.gsh` |

There is **no installer script yet** for these three (a task in [CONTRIBUTING.md](../CONTRIBUTING.md)). The SPIRV-Cross version used so far is
from 2021; newer versions with modern shaders have not been tried.

## Rules your shaders must follow

These are SDL_gpu's own conventions for SPIR-V, so shaders written for SDL_gpu on other platforms already follow them.

Orientation follows SDL_gpu too: clip-space +Y is up, and the viewport, texture and `gl_FragCoord` origin is the top-left. The driver
flips the GX2 viewport so that this holds on the console; without that flip the image of a shader that follows the convention comes out
upside down. `SDL_GPU_GX2_FLIP_VIEWPORT=0` restores the old, unflipped layout (see [COMPATIBILITY.md](COMPATIBILITY.md#driver-hints)).

| Stage | Resource | Set |
|---|---|---|
| Vertex | uniform buffers | `set = 1` |
| Fragment | textures / samplers | `set = 2` |
| Fragment | uniform buffers | `set = 3` |

In HLSL: `register(t0, space2)` for fragment textures, `register(b0, space3)` for fragment uniforms, and so on.
Vertex outputs and fragment inputs must have matching `location`s. Use `#version 450` for GLSL.

## Read-only storage buffers (`--storage`, needs the CafeGLSL `wiiu` fork)

**Whoever uses `wiiu-shaderc --storage` must compile with the CafeGLSL `wiiu` fork, not with the rc1 release.** The official rc1
compiler rejects `readonly buffer` blocks; the fork (`lousyphreak/CafeGLSL`, branch `wiiu`) emits the native vertex fetch for them.
Without `--storage` nothing changes: rc1 stays the default and still rejects storage buffers.

```
tools/build-cafeglsl-wiiu.sh                       # clones the fork at a pinned commit and builds glslcompiler
export GLSLCOMPILER=$PWD/workspace/cafeglsl-wiiu/repo/build-host/cafecompiler/glslcompiler
tools/wiiu-shaderc --storage -vs my.vert -fs my.frag -o my.gsh
```

- If `--storage` is used and `GLSLCOMPILER` is not set, the tool stops with a message pointing here.
- Accepted: `readonly` storage buffers in vertex and fragment shaders, scalar aligned 32-bit loads, static binding. Rejected: writes,
  atomics, runtime array length. A binding cannot be a texture and a buffer at the same time (they share the resource bank).
- The tool translates with GLSL 430 in this mode (330 otherwise).
- **Only needed to compile.** The driver and the console just load the resulting `.gsh`; an app that ships precompiled `.gsh` files
  (like `examples/storage_read`, see its README) needs neither the fork nor `--storage`.
- Read-only storage *textures* (`texelFetch`) do not need the fork: they are ordinary textures.
- Status: the fork is a proof of concept by a single maintainer and is not in upstream CafeGLSL. The read-only path was verified on
  a real console (6/6 tests of `examples/storage_read`). Cemu cannot execute these buffer fetches. The driver side (storage
  buffers/textures in SDL_gpu) is part of the `wut-port` branch of SDL.

## What is rejected (exit code 2)

The tool stops with a plain message instead of producing a shader that would misbehave:

- compute, geometry and tessellation shaders (by extension, or by content in SPIR-V). The driver does run compute: build those shaders with
  `computec` instead ([COMPATIBILITY.md](COMPATIBILITY.md#compute));
- **storage buffers** (SSBO) unless `--storage` is given (see below) and storage images (`imageLoad` / `imageStore`, `RWTexture`);
- 64-bit types;
- sample-rate shading, multiview, multiviewport;
- cubemap arrays.

CafeGLSL adds rejections of its own (GLSL extensions it lacks); the tool turns the ones it recognizes into a hint. Why each feature is
missing, and what could replace it, is in [COMPATIBILITY.md](COMPATIBILITY.md#5-advanced-whats-not-implemented-and-what-could-be-done).

## Exit codes

| Code | Meaning |
|---|---|
| `0` | OK |
| `1` | usage error: missing file, unknown extension, a required tool is missing |
| `2` | the shader uses something GX2 does not support |
| `3` | compilation failed (syntax, SPIRV-Cross or CafeGLSL) |

## Common errors

| Message | Cause |
|---|---|
| *"glslang could not compile"* | A syntax error, or the binding convention above is not followed (check `#version 450` and every `set` / `binding`). |
| Uniforms arrive as zero on the console | The `.gsh` was not made by this tool, or a uniform location was assumed by hand. The SDL_gpu driver sets up block mode and finds the block by itself. |
| The fragment shader does not match the vertex shader | `location`s of the varyings do not match. |

## Checks and known gaps

- `tests/shaders/run_tests.sh`: 3 pairs that must compile (GLSL; GLSL with a texture and a `mat3`; HLSL) and 7 that must fail with a clear message (storage
  buffer, storage image, `double`, compute, geometry, syntax error, missing file). Current result: **10 of 10**.
- The 17 shader pairs of the public `SDL_gpu_examples` convert through SPIR-V and through HLSL: 16 of 17 both ways. The one that does not
  (`PullSpriteBatch.vert`) uses a storage buffer and fails with the storage-buffer message.
- The `.gsh` made from HLSL and from SPIR-V are not byte-identical (the original compilers differ). **Their equivalence on screen has not been checked on the
  console**; the console runs used the SPIR-V ones.
- Unsupported-feature detection reads the disassembled SPIR-V with text searches. A rare case could slip through and be caught later by CafeGLSL, with a worse message.
- `SDL_shadercross` is not part of this tool: it does not emit GLSL.
