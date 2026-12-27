/* MSAA check: a slowly rotating triangle, drawn into a multisample color + depth target and resolved straight into the swapchain.
 * Every five seconds it switches between 4x and 1x. The square in the top left corner says which one is on screen: GREEN = 4x,
 * RED = 1x. The edges must be smooth with the green square and stair-stepped with the red one, before and after opening the HOME
 * menu. Close it from the HOME menu. Messages go to sd:/msaa_check.txt.
 *
 * Built with HOME_IN_PASS (msaa_home_in_pass) it checks HOME in the middle of a render pass instead: events are pumped only between
 * SDL_BeginGPURenderPass and SDL_EndGPURenderPass. It alternates between a 4x RGBA8 target resolved into the swapchain (GREEN square)
 * and a 4x B8G8R8A8 target resolved into a texture that is then blitted (WHITE square). The triangle is ORANGE with smooth edges in both,
 * also after coming back; a blue triangle would mean red and blue got exchanged. */
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <stdio.h>

#include "col_gsh.h"

typedef struct
{
    float x, y, z, r, g, b, a;
} Vtx;

static bool in_pass;
static bool trace;   /* set by HOME: log every step of the frame that was interrupted, to find where a hang is */

static void step(const char *what)
{
    if (trace) {
        note(what);
    }
}

static void note(const char *what)
{
    FILE *f = fopen("fs:/vol/external01/msaa_check.txt", "a");
    if (f) {
        fprintf(f, "%llu ms: %s\n", (unsigned long long)SDL_GetTicks(), what);
        fclose(f);
    }
}

static void SDLCALL to_file(void *u, int category, SDL_LogPriority priority, const char *msg)
{
    (void)u;
    (void)category;
    if (priority >= SDL_LOG_PRIORITY_WARN) {
        note(msg);
    }
}

/* The application events (background, foreground) are never queued: only an event watcher sees them. */
static bool SDLCALL lifecycle(void *u, SDL_Event *e)
{
    (void)u;
    if (e->type == SDL_EVENT_DID_ENTER_BACKGROUND) {
        note(in_pass ? "background (inside a render pass)" : "background (outside a render pass)");
        trace = true;
    } else if (e->type == SDL_EVENT_DID_ENTER_FOREGROUND) {
        note(in_pass ? "foreground again (inside a render pass)" : "foreground again (outside a render pass)");
    }
    return true;
}

static SDL_GPUDevice *dev;

static SDL_GPUShader *shader(SDL_GPUShaderStage stage)
{
    SDL_GPUShaderCreateInfo ci;
    SDL_zero(ci);
    ci.code = col_gsh;
    ci.code_size = col_gsh_len;
    ci.entrypoint = "main";
    ci.format = SDL_GPU_SHADERFORMAT_PRIVATE;
    ci.stage = stage;
    ci.num_uniform_buffers = 1;
    return SDL_CreateGPUShader(dev, &ci);
}

static SDL_GPUGraphicsPipeline *pipeline(SDL_GPUTextureFormat fmt, SDL_GPUSampleCount samples)
{
    SDL_GPUVertexBufferDescription vb = {0, sizeof(Vtx), SDL_GPU_VERTEXINPUTRATE_VERTEX, 0};
    SDL_GPUVertexAttribute at[2] = {{0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, 0}, {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 12}};
    SDL_GPUColorTargetDescription cd;
    SDL_zero(cd);
    cd.format = fmt;
    SDL_GPUGraphicsPipelineCreateInfo pi;
    SDL_zero(pi);
    pi.vertex_shader = shader(SDL_GPU_SHADERSTAGE_VERTEX);
    pi.fragment_shader = shader(SDL_GPU_SHADERSTAGE_FRAGMENT);
    pi.vertex_input_state.vertex_buffer_descriptions = &vb;
    pi.vertex_input_state.num_vertex_buffers = 1;
    pi.vertex_input_state.vertex_attributes = at;
    pi.vertex_input_state.num_vertex_attributes = 2;
    pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    pi.rasterizer_state.enable_depth_clip = true;
    pi.multisample_state.sample_count = samples;
    pi.depth_stencil_state.enable_depth_test = true;
    pi.depth_stencil_state.enable_depth_write = true;
    pi.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_LESS_OR_EQUAL;
    pi.target_info.color_target_descriptions = &cd;
    pi.target_info.num_color_targets = 1;
    pi.target_info.has_depth_stencil_target = true;
    pi.target_info.depth_stencil_format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT;
    return SDL_CreateGPUGraphicsPipeline(dev, &pi);
}

static SDL_GPUTexture *target(SDL_GPUTextureFormat fmt, SDL_GPUSampleCount samples, SDL_GPUTextureUsageFlags usage, Uint32 w, Uint32 h)
{
    SDL_GPUTextureCreateInfo ti;
    SDL_zero(ti);
    ti.type = SDL_GPU_TEXTURETYPE_2D;
    ti.format = fmt;
    ti.usage = usage;
    ti.width = w;
    ti.height = h;
    ti.layer_count_or_depth = 1;
    ti.num_levels = 1;
    ti.sample_count = samples;
    return SDL_CreateGPUTexture(dev, &ti);
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    SDL_SetLogOutputFunction(to_file, NULL);
    note("start");
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        note(SDL_GetError());
        return 1;
    }
    dev = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_PRIVATE, true, NULL);
    SDL_Window *win = SDL_CreateWindow("MSAA check", 1280, 720, 0);
    if (!dev || !win || !SDL_ClaimWindowForGPUDevice(dev, win)) {
        note(SDL_GetError());
        return 1;
    }
    note("window claimed");
    const SDL_GPUTextureFormat fmt = SDL_GetGPUSwapchainTextureFormat(dev, win);
    const SDL_GPUSampleCount counts[2] = {SDL_GPU_SAMPLECOUNT_4, SDL_GPU_SAMPLECOUNT_1};
    SDL_GPUGraphicsPipeline *pipe[2];
    SDL_GPUTexture *ms = target(fmt, SDL_GPU_SAMPLECOUNT_4, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, 1280, 720);
    SDL_GPUTexture *depth[2];
    for (int i = 0; i < 2; i++) {
        pipe[i] = pipeline(fmt, counts[i]);
        depth[i] = target(SDL_GPU_TEXTUREFORMAT_D32_FLOAT, counts[i], SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET, 1280, 720);
    }
#ifdef HOME_IN_PASS
    const SDL_GPUTextureFormat bgra = SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM;
    SDL_GPUGraphicsPipeline *bgra_pipe = pipeline(bgra, SDL_GPU_SAMPLECOUNT_4);
    SDL_GPUTexture *bgra_ms = target(bgra, SDL_GPU_SAMPLECOUNT_4, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, 1280, 720);
    SDL_GPUTexture *bgra_out = target(bgra, SDL_GPU_SAMPLECOUNT_1, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER, 1280, 720);
    if (!bgra_pipe || !bgra_ms || !bgra_out) {
        note(SDL_GetError());
        return 1;
    }
#endif
    note("targets and pipelines created");
    SDL_GPUBufferCreateInfo bi = {SDL_GPU_BUFFERUSAGE_VERTEX, 9 * sizeof(Vtx), 0};
    SDL_GPUBuffer *vb = SDL_CreateGPUBuffer(dev, &bi);
    SDL_GPUTransferBufferCreateInfo tbi = {SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, 9 * sizeof(Vtx), 0};
    SDL_GPUTransferBuffer *tb = SDL_CreateGPUTransferBuffer(dev, &tbi);
    if (!ms || !pipe[0] || !pipe[1] || !depth[0] || !depth[1] || !vb || !tb) {
        note(SDL_GetError());
        return 1;
    }
    SDL_AddEventWatch(lifecycle, NULL);
    note("running");

    bool quit = false;
    int shown = -1;
    while (!quit) {
        SDL_Event e;
#ifdef HOME_IN_PASS
        while (SDL_PeepEvents(&e, 1, SDL_GETEVENT, SDL_EVENT_FIRST, SDL_EVENT_LAST) > 0) {   /* no pumping here */
#else
        while (SDL_PollEvent(&e)) {
#endif
            if (e.type == SDL_EVENT_QUIT) {
                quit = true;
            }
        }
        if (quit) {
            break;
        }
        const Uint64 now = SDL_GetTicks();
        const int mode = (int)((now / 5000) & 1);
        if (mode != shown) {
#ifdef HOME_IN_PASS
            note(mode == 0 ? "4x RGBA8 on screen" : "4x BGRA on screen");
#else
            note(mode == 0 ? "4x on screen" : "1x on screen");
#endif
            shown = mode;
        }

        /* the big triangle (rotating) and the small square that names the mode */
        const float ang = (float)now / 12000.0f, k = 0.75f, aspect = 720.0f / 1280.0f;
        Vtx v[9];
        for (int i = 0; i < 3; i++) {
            const float a = ang + (float)i * 2.0944f;
#ifdef HOME_IN_PASS
            v[i] = (Vtx){SDL_cosf(a) * k * aspect, SDL_sinf(a) * k, 0.5f, 1.0f, 0.5f, 0.0f, 1.0f};
#else
            v[i] = (Vtx){SDL_cosf(a) * k * aspect, SDL_sinf(a) * k, 0.5f, 1.0f, 1.0f, 1.0f, 1.0f};
#endif
        }
#ifdef HOME_IN_PASS
        const float r = mode == 0 ? 0.0f : 1.0f, g = 1.0f, bl = mode == 0 ? 0.0f : 1.0f;
#else
        const float r = mode == 0 ? 0.0f : 1.0f, g = mode == 0 ? 1.0f : 0.0f, bl = 0.0f;
#endif
        const float x0 = -0.93f, x1 = -0.85f, y0 = 0.74f, y1 = 0.88f;
        const float sq[6][2] = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y0}, {x1, y1}, {x0, y1}};
        for (int i = 0; i < 6; i++) {
            v[3 + i] = (Vtx){sq[i][0], sq[i][1], 0.1f, r, g, bl, 1.0f};
        }

        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(dev);
        SDL_GPUTexture *swap = NULL;
        if (!cb || !SDL_WaitAndAcquireGPUSwapchainTexture(cb, win, &swap, NULL, NULL) || !swap) {
            if (cb) {
                SDL_SubmitGPUCommandBuffer(cb);
            }
            SDL_Delay(16);
            continue;
        }
        SDL_memcpy(SDL_MapGPUTransferBuffer(dev, tb, true), v, sizeof(v));
        SDL_UnmapGPUTransferBuffer(dev, tb);
        SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
        SDL_GPUTransferBufferLocation from = {tb, 0};
        SDL_GPUBufferRegion to = {vb, 0, sizeof(v)};
        SDL_UploadToGPUBuffer(cp, &from, &to, true);
        SDL_EndGPUCopyPass(cp);

        SDL_GPUColorTargetInfo ct;
        SDL_zero(ct);
        ct.texture = mode == 0 ? ms : swap;
        ct.clear_color = (SDL_FColor){0.0f, 0.0f, 0.0f, 1.0f};
        ct.load_op = SDL_GPU_LOADOP_CLEAR;
        ct.store_op = mode == 0 ? SDL_GPU_STOREOP_RESOLVE : SDL_GPU_STOREOP_STORE;
        ct.resolve_texture = mode == 0 ? swap : NULL;
        SDL_GPUDepthStencilTargetInfo ds;
        SDL_zero(ds);
#ifdef HOME_IN_PASS
        ds.texture = depth[0];
        if (mode == 1) {
            ct.texture = bgra_ms;
            ct.store_op = SDL_GPU_STOREOP_RESOLVE;
            ct.resolve_texture = bgra_out;
        }
#else
        ds.texture = depth[mode];
#endif
        ds.clear_depth = 1.0f;
        ds.load_op = SDL_GPU_LOADOP_CLEAR;
        ds.store_op = SDL_GPU_STOREOP_DONT_CARE;
        ds.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
        ds.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
        SDL_GPURenderPass *rp = SDL_BeginGPURenderPass(cb, &ct, 1, &ds);
#ifdef HOME_IN_PASS
        SDL_BindGPUGraphicsPipeline(rp, mode == 0 ? pipe[0] : bgra_pipe);
        in_pass = true;
        SDL_PumpEvents();   /* HOME is handled here, in the middle of the pass */
        in_pass = false;
        step("events pumped");
#else
        SDL_BindGPUGraphicsPipeline(rp, pipe[mode]);
#endif
        SDL_GPUBufferBinding bind = {vb, 0};
        SDL_BindGPUVertexBuffers(rp, 0, &bind, 1);
        const float identity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        const float white[4] = {1, 1, 1, 1};
        SDL_PushGPUVertexUniformData(cb, 0, identity, sizeof(identity));
        SDL_PushGPUFragmentUniformData(cb, 0, white, sizeof(white));
        step("uniforms pushed");
        SDL_DrawGPUPrimitives(rp, 9, 1, 0, 0);
        step("draw done");
        SDL_EndGPURenderPass(rp);
        step("render pass ended");
#ifdef HOME_IN_PASS
        if (mode == 1) {
            SDL_GPUBlitInfo blit;
            SDL_zero(blit);
            blit.source.texture = bgra_out;
            blit.destination.texture = swap;
            blit.source.w = blit.destination.w = 1280;
            blit.source.h = blit.destination.h = 720;
            blit.load_op = SDL_GPU_LOADOP_DONT_CARE;
            SDL_BlitGPUTexture(cb, &blit);
        }
#endif
        step("blit done");
        SDL_SubmitGPUCommandBuffer(cb);
        step("frame submitted");
        trace = false;
    }
    note("quit");
    SDL_DestroyGPUDevice(dev);
    note("device destroyed");
    SDL_Quit();
    note("SDL_Quit done");
    return 0;
}
