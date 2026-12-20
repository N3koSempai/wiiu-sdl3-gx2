/* gpu_examples: ejecuta TODOS los ejemplos de SDL_gpu_examples (Caleb Cornett, zlib) sobre el driver SDL_gpu/GX2, uno tras otro,
 * y al final muestra una tabla de compatibilidad en pantalla. Los shaders SPIR-V precompilados de los ejemplos se convierten
 * a .gsh con tools/spv2gsh.sh. Es el cierre de la etapa 2.8 (tabla de compatibilidad).
 *
 * Persistencia: results.txt (en la carpeta de contenido) se escribe ejemplo a ejemplo; si la consola se cuelga en uno, al
 * relanzar ese ejemplo se salta automáticamente y queda marcado como CUELGUE. skip.txt (opcional) lista nombres a saltar. */
#include <SDL3/SDL.h>
#include "Common.h"
#include "suite.h"
#include <coreinit/debug.h>
#include "col_gsh.h"

extern const char *g_CurrentExample;
extern const char *g_BasePath;

#ifdef GPU_SUITE_CEMU
#define RUN_MS 2500     /* Cemu: ejecuciones rápidas */
#else
#define RUN_MS 5000     /* tiempo por ejemplo */
#endif
#define MAX_EX 40

static Example *Examples[] = {
    &ClearScreen_Example, &ClearScreenMultiWindow_Example, &BasicTriangle_Example, &BasicVertexBuffer_Example, &CullMode_Example,
    &BasicStencil_Example, &InstancedIndexed_Example, &TexturedQuad_Example, &TexturedAnimatedQuad_Example, &Clear3DSlice_Example,
    &BasicCompute_Example, &ComputeUniforms_Example, &ToneMapping_Example, &CustomSampling_Example, &DrawIndirect_Example,
    &ComputeSampler_Example, &CopyAndReadback_Example, &CopyConsistency_Example, &Texture2DArray_Example, &TriangleMSAA_Example,
    &Cubemap_Example, &WindowResize_Example, &Blit2DArray_Example, &BlitCube_Example, &BlitMirror_Example,
    &GenerateMipmaps_Example, &Latency_Example, &DepthSampler_Example, &DepthArray_Example, &ComputeSpriteBatch_Example,
    &PullSpriteBatch_Example, &TextureTypeTest_Example, &CompressedTextures_Example, &Bloom_Example, &UploadStride_Example,
};
#define NEX ((int)SDL_arraysize(Examples))

typedef enum { ST_PENDING, ST_OK, ST_OK_WARN, ST_FAIL_INIT, ST_FAIL_RUN, ST_SKIP, ST_CRASH } Status;
typedef struct Res
{
    Status st;
    int frames;
    int nerr;
    char msg[110];
} Res;
static Res g_res[MAX_EX];

static char g_errfirst[110];
static int g_errcount;
static FILE *g_resfile;

static void SDLCALL log_out(void *ud, int cat, SDL_LogPriority pr, const char *msg)
{
    (void)ud; (void)cat;
    char buf[300];
    int j = 0;
    for (int i = 0; msg[i] && j < (int)sizeof(buf) - 6; i++) {
        buf[j++] = msg[i] == '%' ? 'p' : msg[i];
    }
    buf[j++] = '\n';
    buf[j] = 0;
    OSReport(buf);
    bool bad = pr >= SDL_LOG_PRIORITY_ERROR || SDL_strstr(msg, "failed") || SDL_strstr(msg, "Failed") || SDL_strstr(msg, "not supported");
    if (bad && SDL_strstr(msg, "STARTING") == NULL) {
        if (g_errcount == 0) {
            SDL_strlcpy(g_errfirst, msg, sizeof(g_errfirst));
        }
        g_errcount++;
    }
}

#include "font.h"

static void rec(const char *fmt, ...)
{
    if (!g_resfile) {
        return;
    }
    va_list ap;
    va_start(ap, fmt);
    vfprintf(g_resfile, fmt, ap);
    va_end(ap);
    fflush(g_resfile);
}

static bool name_in_file(const char *path, const char *name)
{
    size_t n;
    char *data = (char *)SDL_LoadFile(path, &n);
    if (!data) {
        return false;
    }
    bool found = false;
    char *save = NULL;
    for (char *line = SDL_strtok_r(data, "\r\n", &save); line; line = SDL_strtok_r(NULL, "\r\n", &save)) {
        if (SDL_strcmp(line, name) == 0) {
            found = true;
        }
    }
    SDL_free(data);
    return found;
}

/* ¿qué ejemplo quedó "START" sin "END" en la ejecución anterior? */
static void find_crashed(const char *path, char *out, size_t cap)
{
    out[0] = 0;
    size_t n;
    char *data = (char *)SDL_LoadFile(path, &n);
    if (!data) {
        return;
    }
    char last[64] = "";
    bool open = false;
    char *save = NULL;
    for (char *line = SDL_strtok_r(data, "\r\n", &save); line; line = SDL_strtok_r(NULL, "\r\n", &save)) {
        if (SDL_strncmp(line, "START ", 6) == 0) {
            SDL_strlcpy(last, line + 6, sizeof(last));
            open = true;
        } else if (SDL_strncmp(line, "END ", 4) == 0) {
            open = false;
        }
    }
    if (open) {
        SDL_strlcpy(out, last, cap);
    }
    SDL_free(data);
}

static const char *status_text(Status s)
{
    switch (s) {
    case ST_OK: return "OK";
    case ST_OK_WARN: return "OK CON AVISOS";
    case ST_FAIL_INIT: return "FALLA EN INIT";
    case ST_FAIL_RUN: return "FALLA EN EJECUCION";
    case ST_SKIP: return "OMITIDO";
    case ST_CRASH: return "CUELGUE (EJECUCION ANTERIOR)";
    default: return "?";
    }
}

static void show_summary(void)
{
    SDL_SetHint(SDL_HINT_GPU_DRIVER, "gx2");
    SDL_PropertiesID wp = SDL_CreateProperties();
    SDL_SetNumberProperty(wp, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, 1280);
    SDL_SetNumberProperty(wp, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, 720);
    SDL_SetStringProperty(wp, "SDL.window.create.wiiu.target", "tv");
    SDL_Window *tv = SDL_CreateWindowWithProperties(wp);
    SDL_DestroyProperties(wp);
    S.dev = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_PRIVATE, false, "gx2");
    if (!tv || !S.dev || !SDL_ClaimWindowForGPUDevice(S.dev, tv)) {
        SDL_Log("ERROR resumen: %s", SDL_GetError());
        return;
    }
    S.swap_fmt = SDL_GetGPUSwapchainTextureFormat(S.dev, tv);
    g_q = (Vtx *)SDL_malloc((size_t)MAX_QUADS * 6 * sizeof(Vtx));
    SDL_GPUShader *cvs = mk_shader(col_gsh, col_gsh_len, SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
    SDL_GPUShader *cfs = mk_shader(col_gsh, col_gsh_len, SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 1);
    PipeCfg pc;
    SDL_zero(pc);
    pc.vs = cvs; pc.fs = cfs; pc.cfmt[0] = S.swap_fmt;
    SDL_GPUGraphicsPipeline *pipe = mk_pipe(&pc);
    int nok = 0, nwarn = 0, nfail = 0, nskip = 0;
    for (int i = 0; i < NEX; i++) {
        nok += g_res[i].st == ST_OK;
        nwarn += g_res[i].st == ST_OK_WARN;
        nfail += g_res[i].st == ST_FAIL_INIT || g_res[i].st == ST_FAIL_RUN || g_res[i].st == ST_CRASH;
        nskip += g_res[i].st == ST_SKIP;
    }
    /* dos páginas: 0..17 y 18..34 */
    SDL_GPUBuffer *vb[2] = {NULL, NULL};
    int nv[2] = {0, 0};
    for (int pg = 0; pg < 2; pg++) {
        g_nq = 0;
        text(10, 8, 2, 1, 1, 0.3f, "GPU_EXAMPLES: COMPATIBILIDAD %d/2   OK=%d AVISOS=%d FALLAN=%d OMITIDOS=%d", pg + 1, nok, nwarn, nfail, nskip);
        int from = pg == 0 ? 0 : 18, to = pg == 0 ? 18 : NEX;
        for (int i = from; i < to; i++) {
            const Res *r = &g_res[i];
            float y = 40.0f + 38.0f * (float)(i - from);
            float cr = 0.4f, cg = 1, cb = 0.4f;
            if (r->st == ST_OK_WARN || r->st == ST_SKIP) { cr = 1; cg = 0.9f; cb = 0.3f; }
            if (r->st == ST_FAIL_INIT || r->st == ST_FAIL_RUN || r->st == ST_CRASH) { cr = 1; cg = 0.4f; cb = 0.4f; }
            text(10, y, 2, cr, cg, cb, "%2d %-24s %s (%d FRAMES, %d ERR)", i + 1, Examples[i]->Name, status_text(r->st), r->frames, r->nerr);
            if (r->msg[0]) {
                text(40, y + 17, 1, 0.8f, 0.8f, 0.8f, "%.150s", r->msg);
            }
        }
        nv[pg] = g_nq * 6;
        vb[pg] = mk_buffer(SDL_GPU_BUFFERUSAGE_VERTEX, g_q, (Uint32)nv[pg] * (Uint32)sizeof(Vtx));
    }
    float ident[16], white[4] = {1, 1, 1, 1};
    mat_trs(ident, 0, 0, 1, 1);
    int page = 0, frame = 0;
    Uint64 last = SDL_GetTicks();
    bool run = true;
    while (run) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT) {
                run = false;
            } else if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || e.type == SDL_EVENT_JOYSTICK_BUTTON_DOWN || e.type == SDL_EVENT_KEY_DOWN) {
                page ^= 1;
                last = SDL_GetTicks();
            }
        }
        if (SDL_GetTicks() - last > 12000) {
            page ^= 1;
            last = SDL_GetTicks();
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
        ct.clear_color = (SDL_FColor){0.06f, 0.07f, 0.1f, 1};
        ct.load_op = SDL_GPU_LOADOP_CLEAR;
        ct.store_op = SDL_GPU_STOREOP_STORE;
        SDL_GPURenderPass *rp = SDL_BeginGPURenderPass(cb, &ct, 1, NULL);
        SDL_BindGPUGraphicsPipeline(rp, pipe);
        SDL_GPUBufferBinding b = {vb[page], 0};
        SDL_BindGPUVertexBuffers(rp, 0, &b, 1);
        SDL_PushGPUVertexUniformData(cb, 0, ident, sizeof(ident));
        SDL_PushGPUFragmentUniformData(cb, 0, white, sizeof(white));
        SDL_DrawGPUPrimitives(rp, (Uint32)nv[page], 1, 0, 0);
        SDL_EndGPURenderPass(rp);
        SDL_SubmitGPUCommandBuffer(cb);
        frame++;
    }
}

int main(int argc, char **argv)
{
    (void)argc; (void)argv;
    SDL_SetLogOutputFunction(log_out, NULL);
    SDL_SetLogPriorities(SDL_LOG_PRIORITY_INFO);
#ifdef GPU_SUITE_CEMU
    SDL_SetHint("SDL_GPU_GX2_UBO_INVALIDATE", "perpush");
#endif
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        SDL_Log("Failed to initialize SDL: %s", SDL_GetError());
        return 1;
    }
    InitializeAssetLoader();
    const char *base = g_BasePath;
    char respath[300], skippath[300];
    SDL_snprintf(respath, sizeof(respath), "%sresults.txt", base ? base : "");
    SDL_snprintf(skippath, sizeof(skippath), "%sskip.txt", base ? base : "");
    char onlypath[300];
    SDL_snprintf(onlypath, sizeof(onlypath), "%sonly.txt", base ? base : "");
    size_t only_size = 0;
    void *only_data = SDL_LoadFile(onlypath, &only_size);   /* opcional: si existe, solo corren los ejemplos listados */
    bool have_only = only_data != NULL;
    SDL_free(only_data);
    char crashed[64];
    find_crashed(respath, crashed, sizeof(crashed));
    g_resfile = fopen(respath, "a");
    rec("RUN %d ejemplos, base=%s\n", NEX, base ? base : "(nula)");
    SDL_Log("GPU_EXAMPLES base=%s crashed=%s", base ? base : "(nula)", crashed[0] ? crashed : "-");

    SDL_Gamepad *pad = NULL;
    for (int i = 0; i < NEX; i++) {
        Res *r = &g_res[i];
        const char *name = Examples[i]->Name;
        if (crashed[0] && SDL_strcmp(crashed, name) == 0) {
            r->st = ST_CRASH;
            SDL_strlcpy(r->msg, "la consola se colgo en este ejemplo en la ejecucion anterior (se omite)", sizeof(r->msg));
            continue;
        }
        if (have_only && !name_in_file(onlypath, name)) {
            r->st = ST_SKIP;
            SDL_strlcpy(r->msg, "omitido (only.txt)", sizeof(r->msg));
            continue;
        }
        if (name_in_file(skippath, name)) {
            r->st = ST_SKIP;
            SDL_strlcpy(r->msg, "omitido por skip.txt", sizeof(r->msg));
            continue;
        }
        Context ctx;
        SDL_zero(ctx);
        ctx.ExampleName = name;
        ctx.BasePath = base;
        g_CurrentExample = name;
        g_errcount = 0;
        g_errfirst[0] = 0;
        rec("START %s\n", name);
        SDL_Log("STARTING EXAMPLE: %s", name);
        if (Examples[i]->Init(&ctx) < 0) {
            r->st = ST_FAIL_INIT;
            r->nerr = g_errcount;
            SDL_strlcpy(r->msg, g_errfirst, sizeof(r->msg));
            SDL_Log("Init failed!");
            /* Quit() de un ejemplo a medio inicializar puede colgarse: se limpia a mano (dispositivo y todas las ventanas) */
            if (ctx.Device) {
                SDL_DestroyGPUDevice(ctx.Device);
            }
            int nw = 0;
            SDL_Window **ws = SDL_GetWindows(&nw);
            for (int k = 0; ws && k < nw; k++) {
                SDL_DestroyWindow(ws[k]);
            }
            SDL_free(ws);
            rec("END %s FAIL_INIT %s\n", name, g_errfirst);
            continue;
        }
        Uint64 t0 = SDL_GetTicks(), tprev = t0;
        bool failed = false, skip_next = false;
        int frames = 0;
        while (!failed && !skip_next && SDL_GetTicks() - t0 < RUN_MS) {
            ctx.LeftPressed = ctx.RightPressed = ctx.DownPressed = ctx.UpPressed = false;
            SDL_Event e;
            while (SDL_PollEvent(&e)) {
                if (e.type == SDL_EVENT_GAMEPAD_ADDED && !pad) {
                    pad = SDL_OpenGamepad(e.gdevice.which);
                } else if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
                    switch (e.gbutton.button) {
                    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: skip_next = true; break;
                    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: ctx.LeftPressed = true; break;
                    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: ctx.RightPressed = true; break;
                    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: ctx.DownPressed = true; break;
                    case SDL_GAMEPAD_BUTTON_DPAD_UP: ctx.UpPressed = true; break;
                    default: break;
                    }
                }
            }
            Uint64 now = SDL_GetTicks();
            ctx.DeltaTime = (float)(now - tprev) / 1000.0f;
            tprev = now;
            if (Examples[i]->Update(&ctx) < 0) {
                failed = true;
                SDL_Log("Update failed!");
                break;
            }
            if (Examples[i]->Draw(&ctx) < 0) {
                failed = true;
                SDL_Log("Draw failed!");
                break;
            }
            frames++;
        }
        Examples[i]->Quit(&ctx);
        r->frames = frames;
        r->nerr = g_errcount;
        SDL_strlcpy(r->msg, g_errfirst, sizeof(r->msg));
        r->st = failed ? ST_FAIL_RUN : (g_errcount ? ST_OK_WARN : ST_OK);
        rec("END %s %s frames=%d err=%d %s\n", name, status_text(r->st), frames, g_errcount, g_errfirst);
    }
    rec("FIN\n");
    if (g_resfile) {
        fclose(g_resfile);
    }
    for (int i = 0; i < NEX; i++) {
        SDL_Log("RESULTADO %2d %-24s %s frames=%d err=%d %s", i + 1, Examples[i]->Name, status_text(g_res[i].st), g_res[i].frames,
                g_res[i].nerr, g_res[i].msg);
    }
    show_summary();
    SDL_Quit();
    return 0;
}
