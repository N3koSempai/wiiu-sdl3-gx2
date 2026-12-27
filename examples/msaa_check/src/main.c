/* MSAA check: a slowly rotating triangle, drawn into a multisample color + depth target and resolved straight into the swapchain.
 * Every five seconds it switches between 4x and 1x. The square in the top left corner says which one is on screen: GREEN = 4x,
 * RED = 1x. The edges must be smooth with the green square and stair-stepped with the red one, before and after opening the HOME
 * menu. Close it from the HOME menu. Messages go to sd:/msaa_check.txt. */
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <stdio.h>

#include "col_gsh.h"

typedef struct
{
    float x, y, z, r, g, b, a;
} Vtx;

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
        note("background");
    } else if (e->type == SDL_EVENT_DID_ENTER_FOREGROUND) {
        note("foreground again");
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
        while (SDL_PollEvent(&e)) {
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
            note(mode == 0 ? "4x on screen" : "1x on screen");
            shown = mode;
        }

        /* the big triangle (rotating) and the small square that names the mode */
        const float ang = (float)now / 12000.0f, k = 0.75f, aspect = 720.0f / 1280.0f;
        Vtx v[9];
        for (int i = 0; i < 3; i++) {
            const float a = ang + (float)i * 2.0944f;
            v[i] = (Vtx){SDL_cosf(a) * k * aspect, SDL_sinf(a) * k, 0.5f, 1.0f, 1.0f, 1.0f, 1.0f};
        }
        const float r = mode == 0 ? 0.0f : 1.0f, g = mode == 0 ? 1.0f : 0.0f;
        const float x0 = -0.93f, x1 = -0.85f, y0 = 0.74f, y1 = 0.88f;
        const float sq[6][2] = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y0}, {x1, y1}, {x0, y1}};
        for (int i = 0; i < 6; i++) {
            v[3 + i] = (Vtx){sq[i][0], sq[i][1], 0.1f, r, g, 0.0f, 1.0f};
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
        ds.texture = depth[mode];
        ds.clear_depth = 1.0f;
        ds.load_op = SDL_GPU_LOADOP_CLEAR;
        ds.store_op = SDL_GPU_STOREOP_DONT_CARE;
        ds.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
        ds.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
        SDL_GPURenderPass *rp = SDL_BeginGPURenderPass(cb, &ct, 1, &ds);
        SDL_BindGPUGraphicsPipeline(rp, pipe[mode]);
        SDL_GPUBufferBinding bind = {vb, 0};
        SDL_BindGPUVertexBuffers(rp, 0, &bind, 1);
        const float identity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        const float white[4] = {1, 1, 1, 1};
        SDL_PushGPUVertexUniformData(cb, 0, identity, sizeof(identity));
        SDL_PushGPUFragmentUniformData(cb, 0, white, sizeof(white));
        SDL_DrawGPUPrimitives(rp, 9, 1, 0, 0);
        SDL_EndGPURenderPass(rp);
        SDL_SubmitGPUCommandBuffer(cb);
    }
    note("quit");
    SDL_DestroyGPUDevice(dev);
    SDL_Quit();
    return 0;
}
