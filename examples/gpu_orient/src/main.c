/* gpu_orient: checks SDL_gpu's coordinate and winding conventions on the GX2 backend, drawing directly with SDL_gpu.
 * SDL_gpu: NDC has +Y up, viewport origin top-left, front face counter-clockwise as seen on screen.
 * Four triangles, all with the apex UP on screen (if one points down, Y is flipped):
 *   left half  (cull BACK , front CCW): top-left CCW RED   -> visible        bottom-left CW GREEN  -> culled (absent)
 *   right half (cull FRONT, front CCW): top-right CCW BLUE -> culled (absent) bottom-right CW YELLOW -> visible
 * Expected on screen: a red triangle top-left and a yellow one bottom-right, both pointing up. Nothing else. */
#include <SDL3/SDL.h>
#include <whb/log.h>
#include <whb/log_udp.h>
#include "tri_color_gsh.h"

typedef struct { float x, y, r, g, b, a; } Vtx;

static void SDLCALL log_to_udp(void *ud, int category, SDL_LogPriority prio, const char *msg)
{
    (void)ud; (void)category; (void)prio;
    WHBLogPrintf("%s", msg);
}

static void tri(Vtx *v, float cx, float cy, bool ccw, float r, float g, float b)
{
    const float s = 0.35f;
    Vtx bl = {cx - s, cy - s, r, g, b, 1}, br = {cx + s, cy - s, r, g, b, 1}, top = {cx, cy + s, r, g, b, 1};
    if (ccw) { v[0] = bl; v[1] = br; v[2] = top; }      /* bottom-left, bottom-right, top: CCW with +Y up */
    else     { v[0] = bl; v[1] = top; v[2] = br; }
}

int main(int argc, char **argv)
{
    (void)argc; (void)argv;
    WHBLogUdpInit();
    SDL_SetLogOutputFunction(log_to_udp, NULL);
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        return 1;
    }
#ifdef GPU_ORIENT_CEMU
    SDL_SetHint("SDL_GPU_GX2_UBO_INVALIDATE", "perpush");
#endif
    SDL_GPUDevice *dev = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_PRIVATE, false, NULL);
    SDL_Window *win = SDL_CreateWindow("gpu_orient", 1280, 720, 0);
    if (!dev || !win || !SDL_ClaimWindowForGPUDevice(dev, win)) {
        SDL_Log("gpu_orient: setup failed: %s", SDL_GetError());
        return 1;
    }
    SDL_GPUShaderCreateInfo sci = {0};
    sci.code = tri_color_gsh; sci.code_size = sizeof(tri_color_gsh); sci.format = SDL_GPU_SHADERFORMAT_PRIVATE;
    sci.entrypoint = "main"; sci.num_uniform_buffers = 1;
    sci.stage = SDL_GPU_SHADERSTAGE_VERTEX;
    SDL_GPUShader *vs = SDL_CreateGPUShader(dev, &sci);
    sci.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
    SDL_GPUShader *fs = SDL_CreateGPUShader(dev, &sci);
    if (!vs || !fs) {
        SDL_Log("gpu_orient: shader failed: %s", SDL_GetError());
        return 1;
    }
    SDL_GPUVertexBufferDescription vbd = {0, sizeof(Vtx), SDL_GPU_VERTEXINPUTRATE_VERTEX, 0};
    SDL_GPUVertexAttribute va[2] = {{0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, 0}, {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 8}};
    SDL_GPUColorTargetDescription ctd = {0};
    ctd.format = SDL_GetGPUSwapchainTextureFormat(dev, win);
    SDL_GPUGraphicsPipeline *pipe[2];
    for (int i = 0; i < 2; i++) {
        SDL_GPUGraphicsPipelineCreateInfo pci = {0};
        pci.vertex_shader = vs; pci.fragment_shader = fs;
        pci.vertex_input_state.vertex_buffer_descriptions = &vbd; pci.vertex_input_state.num_vertex_buffers = 1;
        pci.vertex_input_state.vertex_attributes = va; pci.vertex_input_state.num_vertex_attributes = 2;
        pci.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        pci.rasterizer_state.front_face = SDL_GPU_FRONTFACE_COUNTER_CLOCKWISE;
        pci.rasterizer_state.cull_mode = i == 0 ? SDL_GPU_CULLMODE_BACK : SDL_GPU_CULLMODE_FRONT;
        pci.target_info.color_target_descriptions = &ctd; pci.target_info.num_color_targets = 1;
        pipe[i] = SDL_CreateGPUGraphicsPipeline(dev, &pci);
        if (!pipe[i]) {
            SDL_Log("gpu_orient: pipeline %d failed: %s", i, SDL_GetError());
            return 1;
        }
    }
    Vtx verts[12];
    tri(verts + 0, -0.5f, 0.5f, true, 1, 0, 0);     /* TL CCW red    (cull back : visible) */
    tri(verts + 3, -0.5f, -0.5f, false, 0, 1, 0);   /* BL CW  green  (cull back : culled)  */
    tri(verts + 6, 0.5f, 0.5f, true, 0, 0, 1);      /* TR CCW blue   (cull front: culled)  */
    tri(verts + 9, 0.5f, -0.5f, false, 1, 1, 0);    /* BR CW  yellow (cull front: visible) */
    SDL_GPUBufferCreateInfo bci = {SDL_GPU_BUFFERUSAGE_VERTEX, sizeof(verts), 0};
    SDL_GPUBuffer *buf = SDL_CreateGPUBuffer(dev, &bci);
    SDL_GPUTransferBufferCreateInfo tci = {SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, sizeof(verts), 0};
    SDL_GPUTransferBuffer *tb = SDL_CreateGPUTransferBuffer(dev, &tci);
    void *map = SDL_MapGPUTransferBuffer(dev, tb, false);
    SDL_memcpy(map, verts, sizeof(verts));
    SDL_UnmapGPUTransferBuffer(dev, tb);
    SDL_GPUCommandBuffer *up = SDL_AcquireGPUCommandBuffer(dev);
    SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(up);
    SDL_GPUTransferBufferLocation src = {tb, 0};
    SDL_GPUBufferRegion dst = {buf, 0, sizeof(verts)};
    SDL_UploadToGPUBuffer(cp, &src, &dst, false);
    SDL_EndGPUCopyPass(cp);
    SDL_SubmitGPUCommandBuffer(up);

    static const float mvp[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    const float scale = 1.0f;
    SDL_Log("gpu_orient: driver = %s", SDL_GetGPUDeviceDriver(dev));
    for (int i = 0; i < 600; i++) {
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(dev);
        SDL_GPUTexture *sw = NULL;
        if (SDL_WaitAndAcquireGPUSwapchainTexture(cb, win, &sw, NULL, NULL) && sw) {
            SDL_GPUColorTargetInfo cti = {0};
            cti.texture = sw; cti.load_op = SDL_GPU_LOADOP_CLEAR; cti.store_op = SDL_GPU_STOREOP_STORE;
            cti.clear_color = (SDL_FColor){0.12f, 0.12f, 0.12f, 1};
            SDL_GPURenderPass *rp = SDL_BeginGPURenderPass(cb, &cti, 1, NULL);
            SDL_GPUBufferBinding bb = {buf, 0};
            SDL_BindGPUVertexBuffers(rp, 0, &bb, 1);
            SDL_PushGPUVertexUniformData(cb, 0, mvp, sizeof(mvp));
            SDL_PushGPUFragmentUniformData(cb, 0, &scale, sizeof(scale));
            SDL_BindGPUGraphicsPipeline(rp, pipe[0]);
            SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
            SDL_BindGPUGraphicsPipeline(rp, pipe[1]);
            SDL_DrawGPUPrimitives(rp, 6, 1, 6, 0);
            SDL_EndGPURenderPass(rp);
        }
        SDL_SubmitGPUCommandBuffer(cb);
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT) {
                i = 600;
            }
        }
    }
    SDL_WaitForGPUIdle(dev);
    SDL_DestroyGPUDevice(dev);
    SDL_Quit();
    return 0;
}
