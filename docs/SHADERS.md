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

| Stage | Resource | Set |
|---|---|---|
| Vertex | uniform buffers | `set = 1` |
| Fragment | textures / samplers | `set = 2` |
| Fragment | uniform buffers | `set = 3` |

In HLSL: `register(t0, space2)` for fragment textures, `register(b0, space3)` for fragment uniforms, and so on.
Vertex outputs and fragment inputs must have matching `location`s. Use `#version 450` for GLSL.

## What is rejected (exit code 2)

The tool stops with a plain message instead of producing a shader that would misbehave:

- compute, geometry and tessellation shaders (by extension, or by content in SPIR-V);
- **storage buffers** (SSBO) and storage images (`imageLoad` / `imageStore`, `RWTexture`);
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
