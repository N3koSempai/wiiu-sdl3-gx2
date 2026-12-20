/* h0_bench: benchmark base de GX2 directo (punto de comparación de H2).
 *
 * Corre solo, en orden, seis configuraciones sobre la TV (1 pasada de render por frame):
 *   BATCH   = N quads con posiciones/colores ya en el vértice, UN solo draw call (6N vértices).
 *   PERDRAW = N draw calls de 1 quad; en cada uno se suben 2 uniform blocks (mvp 64 B en el vértice y
 *             tinte 16 B en el fragmento). Es el patrón que generaría un driver SDL_gpu.
 *   SMALL = quads de 6 px,  LARGE = quads de 64 px (con solapamiento: prueba de relleno).
 * Por frame mide (con OSGetSystemTime):
 *   CPU   = tiempo hasta terminar de ENVIAR los comandos (antes de GX2DrawDone)
 *   TOTAL = tiempo hasta que la GPU termina (GX2DrawDone)
 *   FRAME = periodo real de frame (incluye vsync, ~16.7 ms si se llega a 60 fps)
 * Se descartan 10 frames de calentamiento y se promedian 120. Al final se muestra la tabla.
 */
#include "h0.h"

#define MAXN 10000
#define WARMUP 10
#define MEASURE 120

typedef struct {
    const char *name;
    int perdraw;
    int n;
    float size_px;
} Config;

static const Config kCfg[] = {
    {"BATCH   1000 SMALL", 0, 1000, 6},
    {"BATCH  10000 SMALL", 0, 10000, 6},
    {"PERDRAW 1000 SMALL", 1, 1000, 6},
    {"PERDRAW 10000 SMALL", 1, 10000, 6},
    {"BATCH  10000 LARGE", 0, 10000, 64},
    {"PERDRAW 10000 LARGE", 1, 10000, 64},
};
#define NCFG ((int)(sizeof(kCfg) / sizeof(kCfg[0])))

typedef struct {
    double cpu_avg, cpu_max, tot_avg, tot_max, frame_ms;
    BOOL done;
} Result;

static Result g_res[NCFG];

static float *g_batch;      /* MAXN * 6 vértices flat */
static float *g_unit;       /* 1 quad blanco, 6 vértices flat */
static uint8_t *g_mvps;     /* MAXN * 256 */
static uint8_t *g_tints;    /* MAXN * 256 */
static BOOL g_ok;

static uint32_t g_seed = 12345;
static float frand(void)
{
    g_seed = g_seed * 1664525u + 1013904223u;
    return (float)((g_seed >> 8) & 0xFFFF) / 65535.0f;
}

static void quad6(float *v, float cx, float cy, float hw, float hh, float r, float g, float b)
{
    const float p[6][2] = {{cx - hw, cy + hh}, {cx + hw, cy + hh}, {cx + hw, cy - hh},
                           {cx - hw, cy + hh}, {cx + hw, cy - hh}, {cx - hw, cy - hh}};
    for (int i = 0; i < 6; i++) {
        v[i * 5 + 0] = p[i][0]; v[i * 5 + 1] = p[i][1];
        v[i * 5 + 2] = r;       v[i * 5 + 3] = g;       v[i * 5 + 4] = b;
    }
}

static BOOL setup(void)
{
    if (!h0_flat_init() || !h0_txt_init()) {
        return FALSE;
    }
    g_batch = h0_alloc(MAXN * 6 * H0_FLAT_STRIDE, GX2_VERTEX_BUFFER_ALIGNMENT);
    g_unit = h0_alloc(6 * H0_FLAT_STRIDE, GX2_VERTEX_BUFFER_ALIGNMENT);
    g_mvps = h0_alloc(MAXN * 256, GX2_UNIFORM_BLOCK_ALIGNMENT);
    g_tints = h0_alloc(MAXN * 256, GX2_UNIFORM_BLOCK_ALIGNMENT);
    if (!g_batch || !g_unit || !g_mvps || !g_tints) {
        WHBLogPrintf("fallo: sin memoria (%u B)", (unsigned)(MAXN * 6 * H0_FLAT_STRIDE + 2 * MAXN * 256));
        return FALSE;
    }
    quad6(g_unit, 0, 0, 0.5f, 0.5f, 1, 1, 1);
    GX2Invalidate(GX2_INVALIDATE_MODE_CPU_ATTRIBUTE_BUFFER, g_unit, 6 * (uint32_t)H0_FLAT_STRIDE);
    return TRUE;
}

/* Prepara los datos de una configuración (fuera de la medición). */
static void prepare(const Config *c, float sw, float sh)
{
    g_seed = 12345;
    float wn = 2.0f * c->size_px / sw, hn = 2.0f * c->size_px / sh;
    for (int i = 0; i < c->n; i++) {
        float cx = frand() * 2.0f - 1.0f, cy = frand() * 2.0f - 1.0f;
        float r = 0.2f + 0.8f * frand(), g = 0.2f + 0.8f * frand(), b = 0.2f + 0.8f * frand();
        if (!c->perdraw) {
            quad6(g_batch + (size_t)i * 30, cx, cy, wn / 2, hn / 2, r, g, b);
        } else {
            float m[16];
            const float tint[4] = {r, g, b, 1.0f};
            h0_mvp(m, wn, hn, 0, cx, cy);
            h0_put_swapped(g_mvps + (size_t)i * 256, m, 16);
            h0_put_swapped(g_tints + (size_t)i * 256, tint, 4);
        }
    }
    if (!c->perdraw) {
        GX2Invalidate(GX2_INVALIDATE_MODE_CPU_ATTRIBUTE_BUFFER, g_batch, (uint32_t)c->n * 6 * (uint32_t)H0_FLAT_STRIDE);
    } else {
        h0_invalidate_uniforms(g_mvps, (uint32_t)c->n * 256);
        h0_invalidate_uniforms(g_tints, (uint32_t)c->n * 256);
    }
}

static void submit(const Config *c)
{
    if (!c->perdraw) {
        h0_flat_use(g_batch, (uint32_t)c->n * 6 * (uint32_t)H0_FLAT_STRIDE);
        h0_flat_uniforms(g_ident_mvp, g_white_tint);
        GX2DrawEx(GX2_PRIMITIVE_MODE_TRIANGLES, (uint32_t)c->n * 6, 0, 1);
    } else {
        h0_flat_use(g_unit, 6 * (uint32_t)H0_FLAT_STRIDE);
        for (int i = 0; i < c->n; i++) {
            h0_flat_uniforms(g_mvps + (size_t)i * 256, g_tints + (size_t)i * 256);
            GX2DrawEx(GX2_PRIMITIVE_MODE_TRIANGLES, 6, 0, 1);
        }
    }
}

static void show_status(int cur, BOOL finished)
{
    h0_txt_clear();
    if (!finished) {
        h0_txt_print(20, 20, 4, 1, 1, 0, "H0 BENCH: CORRIENDO %d/%d", cur + 1, NCFG);
        h0_txt_print(20, 70, 2, 0.8f, 0.8f, 0.8f, "%s", kCfg[cur].name);
    } else {
        h0_txt_print(20, 14, 3, 0.4f, 1, 0.4f, "H0 BENCH: RESULTADOS (US = MICROSEGUNDOS, PROMEDIO DE %d FRAMES)", MEASURE);
        h0_txt_print(20, 48, 2, 0.8f, 0.8f, 0.8f, "CPU=ENVIO DE COMANDOS  TOTAL=HASTA FIN DE GPU  FRAME=PERIODO REAL CON VSYNC");
        for (int i = 0; i < NCFG; i++) {
            const Result *r = &g_res[i];
            float y = 100.0f + 70.0f * (float)i;
            h0_txt_print(20, y, 2, 1, 1, 1, "%d) %s", i + 1, kCfg[i].name);
            h0_txt_print(20, y + 26, 2, 0.6f, 1, 0.6f,
                         "CPU AVG %.0f MAX %.0f   TOTAL AVG %.0f MAX %.0f   FRAME %.2f MS", r->cpu_avg, r->cpu_max,
                         r->tot_avg, r->tot_max, r->frame_ms);
        }
    }
    h0_txt_upload();
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    WHBProcInit();
    WHBLogUdpInit();
    WHBGfxInit();
    g_ok = setup();

    float sw, sh;
    h0_screen_size(&sw, &sh);
    WHBLogPrintf("pantalla TV %.0fx%.0f", sw, sh);

    int cur = 0, frame = 0;
    BOOL finished = !g_ok;
    double cpu_sum = 0, cpu_max = 0, tot_sum = 0, tot_max = 0;
    uint64_t t_frames_start = 0;

    if (g_ok) {
        prepare(&kCfg[0], sw, sh);
        show_status(0, FALSE);
    }

    while (WHBProcIsRunning()) {
        WHBGfxBeginRender();
        WHBGfxBeginRenderTV();
        WHBGfxClearColor(0.10f, 0.10f, 0.12f, 1.0f);

        if (!g_ok) {
            WHBGfxClearColor(0.6f, 0.0f, 0.0f, 1.0f);
        } else if (!finished) {
            uint64_t t0 = h0_now_us();
            submit(&kCfg[cur]);
            uint64_t t1 = h0_now_us();
            GX2DrawDone();
            uint64_t t2 = h0_now_us();

            if (frame == WARMUP) {
                t_frames_start = h0_now_us();
            }
            if (frame >= WARMUP) {
                double cpu = (double)(t1 - t0), tot = (double)(t2 - t0);
                cpu_sum += cpu; tot_sum += tot;
                if (cpu > cpu_max) cpu_max = cpu;
                if (tot > tot_max) tot_max = tot;
            }
            frame++;
            h0_txt_draw();

            if (frame == WARMUP + MEASURE) {
                Result *r = &g_res[cur];
                r->cpu_avg = cpu_sum / MEASURE; r->cpu_max = cpu_max;
                r->tot_avg = tot_sum / MEASURE; r->tot_max = tot_max;
                r->frame_ms = (double)(h0_now_us() - t_frames_start) / 1000.0 / MEASURE;
                r->done = TRUE;
                WHBLogPrintf("%s: cpu avg=%.0f max=%.0f | total avg=%.0f max=%.0f | frame=%.2f ms",
                             kCfg[cur].name, r->cpu_avg, r->cpu_max, r->tot_avg, r->tot_max, r->frame_ms);
                cur++;
                frame = 0; cpu_sum = cpu_max = tot_sum = tot_max = 0;
                if (cur >= NCFG) {
                    finished = TRUE;
                    show_status(0, TRUE);
                } else {
                    prepare(&kCfg[cur], sw, sh);
                    show_status(cur, FALSE);
                }
            }
        } else {
            h0_txt_draw();
        }

        WHBGfxFinishRenderTV();
        WHBGfxBeginRenderDRC();
        WHBGfxClearColor(0.10f, 0.10f, 0.12f, 1.0f);
        WHBGfxFinishRenderDRC();
        WHBGfxFinishRender();
    }
    WHBGfxShutdown();
    WHBProcShutdown();
    return 0;
}
