/* gpu_bench: mismo benchmark que h0_bench pero a través de SDL_gpu + driver GX2 (comparación para H2, D-18).
 * BATCH = N quads en un solo draw; PERDRAW = N draws de 1 quad con push de 2 uniforms (mvp VS + tinte FS) cada uno.
 * CPU = tiempo de grabar (BindPipeline..EndRenderPass); SUBMIT = SubmitGPUCommandBuffer; TOTAL = hasta WaitForGPUIdle. */
#include "suite.h"
#include <coreinit/debug.h>
#include "col_gsh.h"

static void SDLCALL log_out(void *ud, int cat, SDL_LogPriority pr, const char *msg)
{
    (void)ud; (void)cat; (void)pr;
    char buf[300];
    int j = 0;
    for (int i = 0; msg[i] && j < (int)sizeof(buf) - 6; i++) {
        buf[j++] = msg[i] == '%' ? 'p' : msg[i];
    }
    buf[j++] = '\n';
    buf[j] = 0;
    OSReport(buf);
}

#include "font.h"

#define MAXN 10000
#define WARMUP 10
#define MEASURE 120

typedef struct { const char *name; int perdraw; int n; float size_px; int perpush; } Config;   /* perpush: 1 = V1, 0 = V2 región, 2 = V3 región + DCZeroRange */
/* perpush=1: GX2Invalidate en cada push (driver v1); 0: invalidación por región + DCFlushRange (v2). Anillo de 8 MiB en ambos. */
static const Config kCfg[] = {
    {"BATCH   1000 SMALL", 0, 1000, 6, 0},
    {"PERDRAW 2000 SMALL  V1 INV/PUSH", 1, 2000, 6, 1},
    {"PERDRAW 2000 SMALL  V2 REGION", 1, 2000, 6, 0},
    {"PERDRAW 2000 SMALL  V3 REGION+DCZ", 1, 2000, 6, 2},
    {"PERDRAW 10000 SMALL V2 REGION", 1, 10000, 6, 0},
    {"PERDRAW 10000 SMALL V3 REGION+DCZ", 1, 10000, 6, 2},
    {"BATCH  10000 LARGE", 0, 10000, 64, 0},
    {"PERDRAW 10000 LARGE V3 REGION+DCZ", 1, 10000, 64, 2},
};
#define NCFG ((int)SDL_arraysize(kCfg))

typedef struct { double rec_avg, rec_max, sub_avg, tot_avg, tot_max, frame_ms; } Res;
static Res g_res[NCFG];

static Uint32 g_seed = 12345;
static float frand(void)
{
    g_seed = g_seed * 1664525u + 1013904223u;
    return (float)((g_seed >> 8) & 0xFFFF) / 65535.0f;
}

static void quad6(Vtx *v, float cx, float cy, float hw, float hh, float r, float g, float b)
{
    const float p[6][2] = {{cx - hw, cy + hh}, {cx + hw, cy + hh}, {cx + hw, cy - hh},
                           {cx - hw, cy + hh}, {cx + hw, cy - hh}, {cx - hw, cy - hh}};
    for (int i = 0; i < 6; i++) {
        v[i] = (Vtx){p[i][0], p[i][1], 0.5f, r, g, b, 1};
    }
}

static float (*g_mvp)[16];
static float (*g_tint)[4];
static SDL_GPUBuffer *g_batch_vb, *g_unit_vb;

static void prepare(const Config *c, float sw, float sh)
{
    g_seed = 12345;
    float wn = 2.0f * c->size_px / sw, hn = 2.0f * c->size_px / sh;
    Vtx *bv = (Vtx *)SDL_malloc((size_t)c->n * 6 * sizeof(Vtx));
    for (int i = 0; i < c->n; i++) {
        float cx = frand() * 2.0f - 1.0f, cy = frand() * 2.0f - 1.0f;
        float r = 0.2f + 0.8f * frand(), g = 0.2f + 0.8f * frand(), b = 0.2f + 0.8f * frand();
        if (!c->perdraw) {
            quad6(bv + (size_t)i * 6, cx, cy, wn / 2, hn / 2, r, g, b);
        } else {
            mat_trs(g_mvp[i], cx, cy, wn, hn);
            g_tint[i][0] = r; g_tint[i][1] = g; g_tint[i][2] = b; g_tint[i][3] = 1.0f;
        }
    }
    if (g_batch_vb) {
        SDL_ReleaseGPUBuffer(S.dev, g_batch_vb);
        g_batch_vb = NULL;
    }
    if (!c->perdraw) {
        g_batch_vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, bv, (Uint32)((size_t)c->n * 6 * sizeof(Vtx)));
    }
    SDL_free(bv);
}

int main(int argc, char **argv)
{
    (void)argc; (void)argv;
    SDL_SetLogOutputFunction(log_out, NULL);
    SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD);
    SDL_SetHint(SDL_HINT_GPU_DRIVER, "gx2");
    SDL_PropertiesID wp = SDL_CreateProperties();
    SDL_SetNumberProperty(wp, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, 1280);
    SDL_SetNumberProperty(wp, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, 720);
    SDL_SetStringProperty(wp, "SDL.window.create.wiiu.target", "tv");
    SDL_Window *tv = SDL_CreateWindowWithProperties(wp);
    SDL_DestroyProperties(wp);
    S.dev = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_PRIVATE, false, "gx2");
    if (!tv || !S.dev || !SDL_ClaimWindowForGPUDevice(S.dev, tv)) {
        SDL_Log("ERROR: %s", SDL_GetError());
        return 2;
    }
    SDL_SetGPUSwapchainParameters(S.dev, tv, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, SDL_GPU_PRESENTMODE_VSYNC);
    S.swap_fmt = SDL_GetGPUSwapchainTextureFormat(S.dev, tv);

    g_q = (Vtx *)SDL_malloc((size_t)MAX_QUADS * 6 * sizeof(Vtx));
    g_mvp = SDL_malloc(sizeof(float[16]) * MAXN);
    g_tint = SDL_malloc(sizeof(float[4]) * MAXN);
    SDL_GPUShader *vs = mk_shader(col_gsh, col_gsh_len, SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
    SDL_GPUShader *fs = mk_shader(col_gsh, col_gsh_len, SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 1);
    PipeCfg pc;
    SDL_zero(pc);
    pc.vs = vs; pc.fs = fs; pc.cfmt[0] = S.swap_fmt;
    SDL_GPUGraphicsPipeline *pipe = mk_pipe(&pc);
    Vtx unit[6];
    quad6(unit, 0, 0, 0.5f, 0.5f, 1, 1, 1);
    g_unit_vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, unit, sizeof(unit));
    if (!pipe || !g_unit_vb) {
        SDL_Log("ERROR de setup: %s", SDL_GetError());
        return 3;
    }
    const float sw = 1920, sh = 1080;   /* tamaño lógico; el objetivo es el coste por draw, igual en ambos bancos */
    float ident[16], white[4] = {1, 1, 1, 1};
    mat_trs(ident, 0, 0, 1, 1);

    int cur = 0, frame = 0;
    bool finished = false;
    double rec_sum = 0, rec_max = 0, sub_sum = 0, tot_sum = 0, tot_max = 0;
    Uint64 t_start = 0;
    SDL_GPUBuffer *page_vb = NULL;
    int page_nv = 0;
    prepare(&kCfg[0], sw, sh);

    bool run = true;
    while (run) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT) {
                run = false;
            }
        }
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
        SDL_GPUTexture *sc = NULL;
        SDL_WaitAndAcquireGPUSwapchainTexture(cb, tv, &sc, NULL, NULL);
        if (!sc) {
            SDL_SubmitGPUCommandBuffer(cb);
            continue;
        }
        SDL_GPUColorTargetInfo ct;
        SDL_zero(ct);
        ct.texture = sc;
        ct.clear_color = (SDL_FColor){0.10f, 0.10f, 0.12f, 1.0f};
        ct.load_op = SDL_GPU_LOADOP_CLEAR;
        ct.store_op = SDL_GPU_STOREOP_STORE;
        if (!finished) {
            const Config *c = &kCfg[cur];
            SDL_SetHint("SDL_GPU_GX2_UBO_INVALIDATE", c->perpush == 1 ? "perpush" : (c->perpush == 2 ? "region_dcz" : "region"));
            Uint64 t0 = SDL_GetPerformanceCounter();
            SDL_GPURenderPass *rp = SDL_BeginGPURenderPass(cb, &ct, 1, NULL);
            SDL_BindGPUGraphicsPipeline(rp, pipe);
            if (!c->perdraw) {
                SDL_GPUBufferBinding b = {g_batch_vb, 0};
                SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
                SDL_PushGPUVertexUniformData(cb, 0, ident, sizeof(ident));
                SDL_PushGPUFragmentUniformData(cb, 0, white, sizeof(white));
                SDL_DrawGPUPrimitives(rp, (Uint32)c->n * 6, 1, 0, 0);
            } else {
                SDL_GPUBufferBinding b = {g_unit_vb, 0};
                SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
                for (int i = 0; i < c->n; i++) {
                    SDL_PushGPUVertexUniformData(cb, 0, g_mvp[i], sizeof(float[16]));
                    SDL_PushGPUFragmentUniformData(cb, 0, g_tint[i], sizeof(float[4]));
                    SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
                }
            }
            SDL_EndGPURenderPass(rp);
            Uint64 t1 = SDL_GetPerformanceCounter();
            SDL_SubmitGPUCommandBuffer(cb);
            Uint64 t1b = SDL_GetPerformanceCounter();
            SDL_WaitForGPUIdle(S.dev);
            Uint64 t2 = SDL_GetPerformanceCounter();
            double us = 1e6 / (double)SDL_GetPerformanceFrequency();
            if (frame == WARMUP) {
                t_start = SDL_GetPerformanceCounter();
            }
            if (frame >= WARMUP) {
                double rec = (double)(t1 - t0) * us, tot = (double)(t2 - t0) * us;
                rec_sum += rec; sub_sum += (double)(t1b - t1) * us; tot_sum += tot;
                if (rec > rec_max) rec_max = rec;
                if (tot > tot_max) tot_max = tot;
            }
            frame++;
            if (frame == WARMUP + MEASURE) {
                Res *r = &g_res[cur];
                r->rec_avg = rec_sum / MEASURE; r->rec_max = rec_max; r->sub_avg = sub_sum / MEASURE;
                r->tot_avg = tot_sum / MEASURE; r->tot_max = tot_max;
                r->frame_ms = (double)(SDL_GetPerformanceCounter() - t_start) * 1000.0 / (double)SDL_GetPerformanceFrequency() / MEASURE;
                SDL_Log("%s: rec avg=%.0f max=%.0f | submit avg=%.0f | total avg=%.0f max=%.0f | frame=%.2f ms", kCfg[cur].name,
                        r->rec_avg, r->rec_max, r->sub_avg, r->tot_avg, r->tot_max, r->frame_ms);
                cur++;
                frame = 0; rec_sum = rec_max = sub_sum = tot_sum = tot_max = 0;
                if (cur >= NCFG) {
                    finished = true;
                    g_nq = 0;
                    text(20, 14, 3, 0.4f, 1, 0.4f, "GPU_BENCH (SDL_GPU/GX2): US, PROMEDIO DE %d FRAMES", MEASURE);
                    text(20, 48, 2, 0.8f, 0.8f, 0.8f, "REC=GRABAR  SUBMIT=ENVIAR  TOTAL=HASTA GPU IDLE  FRAME=PERIODO CON VSYNC");
                    for (int i = 0; i < NCFG; i++) {
                        const Res *q = &g_res[i];
                        float y = 92.0f + 70.0f * (float)i;
                        text(20, y, 2, 1, 1, 1, "%d) %s", i + 1, kCfg[i].name);
                        text(20, y + 26, 2, 0.6f, 1, 0.6f, "REC %.0f MAX %.0f  SUBMIT %.0f  TOTAL %.0f MAX %.0f  FRAME %.2f MS",
                             q->rec_avg, q->rec_max, q->sub_avg, q->tot_avg, q->tot_max, q->frame_ms);
                    }
                    page_nv = g_nq * 6;
                    page_vb = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, g_q, (Uint32)page_nv * (Uint32)sizeof(Vtx));
                } else {
                    prepare(&kCfg[cur], sw, sh);
                }
            }
        } else {
            SDL_GPURenderPass *rp = SDL_BeginGPURenderPass(cb, &ct, 1, NULL);
            SDL_BindGPUGraphicsPipeline(rp, pipe);
            SDL_GPUBufferBinding b = {page_vb, 0};
            SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
            SDL_PushGPUVertexUniformData(cb, 0, ident, sizeof(ident));
            SDL_PushGPUFragmentUniformData(cb, 0, white, sizeof(white));
            /* el texto está en coordenadas 1280x720 hacia abajo: mismo mapeo que gpu_suite (ya normalizado) */
            SDL_DrawGPUPrimitives(rp, (Uint32)page_nv, 1, 0, 0);
            SDL_EndGPURenderPass(rp);
            SDL_SubmitGPUCommandBuffer(cb);
        }
    }
    SDL_WaitForGPUIdle(S.dev);
    SDL_DestroyGPUDevice(S.dev);
    SDL_Quit();
    return 0;
}
