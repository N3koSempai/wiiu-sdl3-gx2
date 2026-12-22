/* gpu_extra: pruebas interactivas del driver SDL_gpu/GX2 que no se pueden autoverificar sin alguien que mire la pantalla:
 *  - GamePad: una ventana por pantalla (TV y GamePad) con contenido distinto en cada una.
 *  - HOME: pulsar HOME (menú de Wii U) y volver. Comprueba la recuperación de MEM1.
 *      A) render target en MEM1 redibujado cada frame            -> debe seguir funcionando.
 *      B) render target en MEM1 dibujado UNA vez                 -> su contenido se pierde (esperado) pero no debe colgar.
 *      C) textura normal (MEM2) subida una vez                   -> debe sobrevivir intacta.
 *      D) render target en MEM2 dibujado UNA vez                 -> debe sobrevivir intacto.
 *  Cada panel muestra su estado (comprobado por lectura) además de la imagen. */
#include "suite.h"
#include <coreinit/debug.h>
/* API interna del backend de vídeo de Wii U (símbolos de libSDL3.a): aviso de pérdida/recuperación del primer plano (HOME) */
typedef void (*WIIU_ForegroundListener)(bool acquired, void *userdata);
bool WIIU_AddForegroundListener(WIIU_ForegroundListener callback, void *userdata);
#include "col_gsh.h"
#include "tex_gsh.h"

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

#define DW 1280.0f
#define DH 720.0f

static int g_release_count, g_acquire_count;
static bool g_no_readback_known;
static void fg_listener(bool acquired, void *ud)
{
    (void)ud;
    if (acquired) {
        g_acquire_count++;
    } else {
        g_release_count++;
    }
}

static SDL_GPUGraphicsPipeline *g_pcol, *g_ptex;
static SDL_GPUBuffer *g_unit_col, *g_unit_tex;
static SDL_GPUSampler *g_samp;

typedef struct Panel
{
    const char *title;
    SDL_GPUTexture *tex;
    bool live;           /* se redibuja cada frame */
    bool ok;             /* última comprobación por lectura */
    bool checked;
    int exp[3];
} Panel;

static Panel g_p[4];

static void place(float *m, float x, float y, float w, float h)
{
    mat_trs(m, -1.0f + (2.0f * x + w) / DW, -1.0f + (2.0f * y + h) / DH, w / DW, h / DH);
}

static void clear_rt(SDL_GPUTexture *rt, float r, float g, float b)
{
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
    SDL_GPUColorTargetInfo ct;
    SDL_zero(ct);
    ct.texture = rt;
    ct.clear_color = (SDL_FColor){r, g, b, 1};
    ct.load_op = SDL_GPU_LOADOP_CLEAR;
    ct.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPURenderPass *rp = SDL_BeginGPURenderPass(cb, &ct, 1, NULL);
    SDL_EndGPURenderPass(rp);
    SDL_GPUFence *f = SDL_SubmitGPUCommandBufferAndAcquireFence(cb);
    if (f) {
        SDL_WaitForGPUFences(S.dev, true, &f, 1);
        SDL_ReleaseGPUFence(S.dev, f);
    }
}

static Uint8 *dl_c(SDL_GPUTexture *t)
{
    bool keep = g_no_readback;
    g_no_readback = false;   /* las texturas normales sí se pueden leer en Cemu */
    Uint8 *img = download_rt(t, RT_W, RT_H);
    g_no_readback = keep;
    return img;
}

static bool check_rt(SDL_GPUTexture *rt, int r, int g, int b)
{
    Uint8 *img = download_rt(rt, RT_W, RT_H);
    if (!img) {
        return true;   /* sin lectura en este entorno */
    }
    bool ok = near_px(img, RT_W, 64, 64, r, g, b, 10);
    SDL_free(img);
    return ok;
}

static void draw_panels(SDL_GPUCommandBuffer *cb, SDL_GPURenderPass *rp, int frame)
{
    SDL_GPUBufferBinding bt = {g_unit_tex, 0};
    SDL_BindGPUGraphicsPipeline(rp, g_ptex);
    SDL_BindGPUVertexBuffers(rp, 0, &bt, 1);
    float white[4] = {1, 1, 1, 1};
    for (int i = 0; i < 4; i++) {
        if (!g_p[i].tex) {
            continue;
        }
        float m[16];
        place(m, 40.0f + 300.0f * (float)i, 250.0f, 260.0f, 260.0f);
        SDL_PushGPUVertexUniformData(cb, 0, m, sizeof(m));
        SDL_PushGPUFragmentUniformData(cb, 0, white, sizeof(white));
        SDL_GPUTextureSamplerBinding tb = {g_p[i].tex, g_samp};
        SDL_BindGPUFragmentSamplers(rp, 0, &tb, 1);
        SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
    }
    /* cuadrado animado: demuestra que la ventana se actualiza */
    SDL_GPUBufferBinding bc = {g_unit_col, 0};
    SDL_BindGPUGraphicsPipeline(rp, g_pcol);
    SDL_BindGPUVertexBuffers(rp, 0, &bc, 1);
    float m[16];
    float t = (float)(frame % 240) / 240.0f;
    place(m, 40.0f + 1100.0f * t, 600.0f, 60.0f, 60.0f);
    SDL_PushGPUVertexUniformData(cb, 0, m, sizeof(m));
    SDL_PushGPUFragmentUniformData(cb, 0, white, sizeof(white));
    SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
}

int main(int argc, char **argv)
{
    (void)argc; (void)argv;
    SDL_SetLogOutputFunction(log_out, NULL);
    SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD);
#ifdef GPU_SUITE_CEMU
    SDL_SetHint("SDL_GPU_GX2_UBO_INVALIDATE", "perpush");
#endif
    SDL_SetHint(SDL_HINT_GPU_DRIVER, "gx2");
    SDL_PropertiesID wp = SDL_CreateProperties();
    SDL_SetNumberProperty(wp, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, 1280);
    SDL_SetNumberProperty(wp, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, 720);
    SDL_SetStringProperty(wp, "SDL.window.create.wiiu.target", "tv");
    SDL_Window *tv = SDL_CreateWindowWithProperties(wp);
    SDL_SetStringProperty(wp, "SDL.window.create.wiiu.target", "gamepad");
    SDL_Window *drc = SDL_CreateWindowWithProperties(wp);
    SDL_DestroyProperties(wp);
    SDL_SetHint("SDL_GPU_GX2_FLIP_VIEWPORT", "0");   /* geometry written with +Y down in NDC (the older layout) */
    S.dev = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_PRIVATE, false, "gx2");
    if (!tv || !S.dev || !SDL_ClaimWindowForGPUDevice(S.dev, tv)) {
        SDL_Log("ERROR: %s", SDL_GetError());
        return 2;
    }
    bool has_drc = drc && SDL_ClaimWindowForGPUDevice(S.dev, drc);
    SDL_SetGPUSwapchainParameters(S.dev, tv, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, SDL_GPU_PRESENTMODE_VSYNC);
    if (has_drc) {
        SDL_SetGPUSwapchainParameters(S.dev, drc, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, SDL_GPU_PRESENTMODE_VSYNC);
    }
    S.swap_fmt = SDL_GetGPUSwapchainTextureFormat(S.dev, tv);
    WIIU_AddForegroundListener(fg_listener, NULL);
    SDL_Log("GamePad: ventana %s", has_drc ? "reclamada" : "NO disponible");

    g_q = (Vtx *)SDL_malloc((size_t)MAX_QUADS * 6 * sizeof(Vtx));
    SDL_GPUShader *cvs = mk_shader(col_gsh, col_gsh_len, SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
    SDL_GPUShader *cfs = mk_shader(col_gsh, col_gsh_len, SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 1);
    SDL_GPUShader *tvs = mk_shader(tex_gsh, tex_gsh_len, SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
    SDL_GPUShader *tfs = mk_shader(tex_gsh, tex_gsh_len, SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 1);
    PipeCfg pc;
    SDL_zero(pc);
    pc.vs = cvs; pc.fs = cfs; pc.cfmt[0] = S.swap_fmt;
    g_pcol = mk_pipe(&pc);
    SDL_zero(pc);
    pc.vs = tvs; pc.fs = tfs; pc.layout = 3; pc.cfmt[0] = S.swap_fmt;
    g_ptex = mk_pipe(&pc);
    Vtx uc[6];
    {
        const float p[6][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, -1}, {1, 1}, {-1, 1}};
        for (int i = 0; i < 6; i++) {
            uc[i] = (Vtx){p[i][0], p[i][1], 0.5f, 1, 1, 1, 1};
        }
    }
    g_unit_col = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, uc, sizeof(uc));
    VtxTex ut[6] = {{-1, -1, 0.5f, 0, 0}, {1, -1, 0.5f, 1, 0}, {1, 1, 0.5f, 1, 1}, {-1, -1, 0.5f, 0, 0}, {1, 1, 0.5f, 1, 1}, {-1, 1, 0.5f, 0, 1}};
    g_unit_tex = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, ut, sizeof(ut));
    SDL_GPUSamplerCreateInfo si;
    SDL_zero(si);
    si.min_filter = si.mag_filter = SDL_GPU_FILTER_NEAREST;
    si.address_mode_u = si.address_mode_v = si.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    g_samp = SDL_CreateGPUSampler(S.dev, &si);

    /* paneles */
    g_p[0].title = "A) RT MEM1 REDIBUJADO CADA FRAME";
    g_p[1].title = "B) RT MEM1 DIBUJADO UNA VEZ";
    g_p[2].title = "C) TEXTURA MEM2 SUBIDA UNA VEZ";
    g_p[3].title = "D) RT MEM2 DIBUJADO UNA VEZ";
    SDL_SetHint("SDL_GPU_GX2_RT_MEMORY", "mem1");
    g_p[0].tex = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    g_p[1].tex = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    SDL_SetHint("SDL_GPU_GX2_RT_MEMORY", "mem2");
    g_p[3].tex = mk_rt(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 0);
    SDL_SetHint("SDL_GPU_GX2_RT_MEMORY", NULL);
    Uint8 chk[RT_W * RT_H * 4];
    for (int y = 0; y < RT_H; y++) {
        for (int x = 0; x < RT_W; x++) {
            Uint8 *px = chk + (y * RT_W + x) * 4;
            bool c = ((x / 16) + (y / 16)) & 1;
            px[0] = (Uint8)(c ? 220 : 30);
            px[1] = (Uint8)(c ? 220 : 120);
            px[2] = (Uint8)(c ? 30 : 220);
            px[3] = 255;
        }
    }
    g_p[2].tex = mk_tex(RT_W, RT_H, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 1, chk, sizeof(chk));
    g_p[1].exp[0] = 200; g_p[1].exp[1] = 60; g_p[1].exp[2] = 200;
    g_p[3].exp[0] = 60; g_p[3].exp[1] = 200; g_p[3].exp[2] = 200;
    if (g_p[1].tex) clear_rt(g_p[1].tex, 200 / 255.0f, 60 / 255.0f, 200 / 255.0f);
    if (g_p[3].tex) clear_rt(g_p[3].tex, 60 / 255.0f, 200 / 255.0f, 200 / 255.0f);
    g_p[0].live = true;
    /* calibración: ¿se puede leer un render target? (Cemu no) */
    if (g_p[3].tex) {
        Uint8 *img = download_rt(g_p[3].tex, RT_W, RT_H);
        if (img) {
            g_no_readback = !near_px(img, RT_W, 64, 64, 60, 200, 200, 10);
            SDL_free(img);
        } else {
            g_no_readback = true;
        }
        g_no_readback_known = true;
    }

    SDL_GPUBuffer *text_vb[2] = {NULL, NULL};
    int text_nv[2] = {0, 0};
    char last_text[2][600] = {"", ""};
    Uint64 t0 = SDL_GetTicks();
    int frame = 0;
    bool run = true;
    while (run) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT) {
                run = false;
            }
        }
        /* A: se redibuja con un color que cambia lentamente */
        float ca = (float)(frame % 180) / 180.0f;
        if (g_p[0].tex) {
            clear_rt(g_p[0].tex, ca, 1.0f - ca, 0.3f);
        }
        if (frame % 20 == 0) {
            g_p[0].ok = g_p[0].tex ? check_rt(g_p[0].tex, (int)(ca * 255), (int)((1.0f - ca) * 255), 76) : false;
            g_p[0].checked = true;
            g_p[1].ok = g_p[1].tex ? check_rt(g_p[1].tex, 200, 60, 200) : false;
            g_p[1].checked = true;
            g_p[3].ok = g_p[3].tex ? check_rt(g_p[3].tex, 60, 200, 200) : false;
            g_p[3].checked = true;
            Uint8 *img = g_p[2].tex ? dl_c(g_p[2].tex) : NULL;
            g_p[2].ok = img && near_px(img, RT_W, 8, 8, 30, 120, 220, 6) && near_px(img, RT_W, 24, 8, 220, 220, 30, 6);
            g_p[2].checked = true;
            SDL_free(img);
        }
        for (int w = 0; w < (has_drc ? 2 : 1); w++) {
            SDL_Window *win = w == 0 ? tv : drc;
            /* texto de la ventana */
            g_nq = 0;
            char txt[600];
            Uint32 secs = (Uint32)((SDL_GetTicks() - t0) / 1000);
            if (w == 0) {
                text(20, 14, 3, 1, 1, 0.3f, "GPU_EXTRA: PANTALLA TV");
                text(20, 50, 2, 0.8f, 0.8f, 0.8f, "PULSA HOME, ESPERA UNOS SEGUNDOS Y VUELVE A LA APP");
                text(20, 74, 2, 0.8f, 0.8f, 0.8f, "HOME SALIDAS=%d  ENTRADAS=%d   TIEMPO %us   FRAME %d", g_release_count, g_acquire_count, secs, frame);
                for (int i = 0; i < 4; i++) {
                    float x = 40.0f + 300.0f * (float)i;
                    text(x, 205, 1, 1, 1, 1, "%s", g_p[i].title);
                    bool ok = g_p[i].ok;
                    text(x, 520, 3, (ok || (g_no_readback && i != 2)) ? 0.3f : 1, (ok || (g_no_readback && i != 2)) ? 1 : 0.3f, 0.3f, "%s", !g_p[i].checked ? "..." : ((g_no_readback && i != 2) ? "N/D" : (ok ? "OK" : (i == 1 ? "PERDIDO" : "FALLO"))));
                }
                text(40, 560, 1, 0.7f, 0.7f, 0.7f, "B PUEDE PERDER SU CONTENIDO TRAS HOME (ESPERADO). A, C Y D DEBEN QUEDAR EN OK.");
                text(40, 575, 1, 0.7f, 0.7f, 0.7f, "SI LA APP SE CUELGA O A/C/D FALLAN TRAS HOME, ES UN FALLO DEL DRIVER.");
                if (g_no_readback) {
                    text(40, 595, 1, 1, 0.8f, 0.3f, "ESTE ENTORNO NO PERMITE LEER RENDER TARGETS: A, B Y D SE JUZGAN A OJO (N/D).");
                }
            } else {
                text(20, 14, 3, 0.4f, 1, 1, "GPU_EXTRA: PANTALLA GAMEPAD");
                text(20, 50, 2, 1, 1, 1, "SI VES ESTO, LA VENTANA DEL GAMEPAD FUNCIONA");
                text(20, 74, 2, 0.8f, 0.8f, 0.8f, "HOME SALIDAS=%d  ENTRADAS=%d   FRAME %d", g_release_count, g_acquire_count, frame);
            }
            (void)txt;
            /* el texto cambia con cada frame (contadores): se reconstruye el buffer solo si cambió */
            char sig[600];
            snprintf(sig, sizeof(sig), "%d|%d|%d|%d|%d|%d%d%d%d|%d%d%d%d", w, g_release_count, g_acquire_count, (int)(secs), (int)(frame / 30),
                     g_p[0].ok, g_p[1].ok, g_p[2].ok, g_p[3].ok, g_p[0].checked, g_p[1].checked, g_p[2].checked, g_p[3].checked);
            if (SDL_strcmp(sig, last_text[w]) != 0) {
                SDL_strlcpy(last_text[w], sig, sizeof(last_text[w]));
                if (text_vb[w]) {
                    SDL_ReleaseGPUBuffer(S.dev, text_vb[w]);
                }
                text_nv[w] = g_nq * 6;
                text_vb[w] = text_nv[w] ? mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, g_q, (Uint32)text_nv[w] * (Uint32)sizeof(Vtx)) : NULL;
            }
            SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(S.dev);
            SDL_GPUTexture *sc = NULL;
            SDL_WaitAndAcquireGPUSwapchainTexture(cb, win, &sc, NULL, NULL);
            if (!sc) {
                SDL_SubmitGPUCommandBuffer(cb);
                continue;
            }
            SDL_GPUColorTargetInfo ct;
            SDL_zero(ct);
            ct.texture = sc;
            ct.clear_color = w == 0 ? (SDL_FColor){0.08f, 0.09f, 0.12f, 1} : (SDL_FColor){0.25f, 0.08f, 0.30f, 1};
            ct.load_op = SDL_GPU_LOADOP_CLEAR;
            ct.store_op = SDL_GPU_STOREOP_STORE;
            SDL_GPURenderPass *rp = SDL_BeginGPURenderPass(cb, &ct, 1, NULL);
            float ident[16], white[4] = {1, 1, 1, 1};
            mat_trs(ident, 0, 0, 1, 1);
            if (text_vb[w]) {
                SDL_BindGPUGraphicsPipeline(rp, g_pcol);
                SDL_GPUBufferBinding b = {text_vb[w], 0};
                SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
                SDL_PushGPUVertexUniformData(cb, 0, ident, sizeof(ident));
                SDL_PushGPUFragmentUniformData(cb, 0, white, sizeof(white));
                SDL_DrawGPUPrimitives(rp, (Uint32)text_nv[w], 1, 0, 0);
            }
            if (w == 0) {
                draw_panels(cb, rp, frame);
            } else {
                /* GamePad: cuadrado animado grande */
                SDL_BindGPUGraphicsPipeline(rp, g_pcol);
                SDL_GPUBufferBinding b = {g_unit_col, 0};
                SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
                float m[16];
                float t = (float)(frame % 120) / 120.0f;
                place(m, 40.0f + 800.0f * t, 300.0f, 200.0f, 200.0f);
                SDL_PushGPUVertexUniformData(cb, 0, m, sizeof(m));
                float tint[4] = {1.0f - t, t, 1.0f, 1.0f};
                SDL_PushGPUFragmentUniformData(cb, 0, tint, sizeof(tint));
                SDL_DrawGPUPrimitives(rp, 6, 1, 0, 0);
            }
            SDL_EndGPURenderPass(rp);
            SDL_SubmitGPUCommandBuffer(cb);
        }
        frame++;
    }
    SDL_WaitForGPUIdle(S.dev);
    SDL_DestroyGPUDevice(S.dev);
    SDL_Quit();
    return 0;
}
