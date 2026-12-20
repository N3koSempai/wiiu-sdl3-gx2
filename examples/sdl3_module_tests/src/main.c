/* Pruebas del módulo SDL3 por etapas (una app por etapa; ver CMakeLists.txt). Cada paso se anota en
 * sd:/sdl3_trace.txt ANTES de ejecutarse: si la consola se cuelga, la última línea dice dónde.
 *   T1 (basico):   sin vídeo. SDL_GetVersion, SDL_malloc/free, SDL_snprintf, SDL_GetTicks, mutex, SDL_Init(0)
 *   T2 (init):     SDL_Init(VIDEO) + SDL_Quit
 *   T3 (renderer): ventana + renderer 2D: rojo/verde/azul y cierre
 *   T4 (gpu):      dispositivo SDL_gpu + ventana + clear rojo/magenta/cian/blanco
 * Al terminar, el resultado se muestra en pantalla (consola de texto) y se anota en la traza. */
#include <SDL3/SDL.h>
#include <coreinit/screen.h>
#include <coreinit/time.h>
#include <coreinit/thread.h>
#include <whb/proc.h>
#include <proc_ui/procui.h>
#include <whb/log.h>
#include <whb/log_console.h>
#include <sysapp/launch.h>
#include <stdio.h>
#include <string.h>

#ifndef TEST_NAME
#define TEST_NAME "T?"
#endif
#define TRACE_FILE "fs:/vol/external01/sdl3_trace.txt"

void sdl3_import_trace(const char *msg) {
    FILE *f = fopen(TRACE_FILE, "a");
    if (f) { fprintf(f, "[%s] %s\n", TEST_NAME, msg); fflush(f); fclose(f); }
}
#define STEP(s) sdl3_import_trace(s)

static char report[1800]; static int rlen;
static void say(const char *fmt, ...) __attribute__((format(printf,1,2)));
#include <stdarg.h>
static void say(const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    rlen += vsnprintf(report + rlen, sizeof(report) - rlen, fmt, ap); va_end(ap);
    if (rlen > (int) sizeof(report) - 1) rlen = sizeof(report) - 1;
}
static int fails;
#define CHECK(c, what) do { int ok_ = !!(c); STEP(ok_ ? "OK: " what : "FALLO: " what); say("%s %s\n", ok_ ? "OK   " : "FALLA", what); if (!ok_) fails++; } while (0)

static void pump(void) { SDL_Event e; while (SDL_PollEvent(&e)) {} }

static void t_basico(void) {
    STEP("SDL_GetVersion");
    int v = SDL_GetVersion();
    say("SDL en ejecucion: %d.%d.%d\n", SDL_VERSIONNUM_MAJOR(v), SDL_VERSIONNUM_MINOR(v), SDL_VERSIONNUM_MICRO(v));
    CHECK(v >= SDL_VERSIONNUM(3, 4, 0), "SDL_GetVersion >= 3.4.0");
    STEP("SDL_malloc"); void *p = SDL_malloc(1 << 20);
    CHECK(p != NULL, "SDL_malloc(1 MiB)");
    STEP("SDL_free"); SDL_free(p);
    STEP("SDL_snprintf"); char b[64]; SDL_snprintf(b, sizeof b, "%d-%s-%.2f", 42, "ok", 1.5);
    CHECK(strcmp(b, "42-ok-1.50") == 0, "SDL_snprintf (variadica, con float)");
    STEP("SDL_GetTicks"); Uint64 t0 = SDL_GetTicks(); SDL_Delay(50); Uint64 t1 = SDL_GetTicks();
    CHECK(t1 >= t0 + 40 && t1 < t0 + 500, "SDL_GetTicks/SDL_Delay (~50 ms)");
    STEP("SDL_CreateMutex"); SDL_Mutex *m = SDL_CreateMutex();
    CHECK(m != NULL, "SDL_CreateMutex");
    if (m) { SDL_LockMutex(m); SDL_UnlockMutex(m); SDL_DestroyMutex(m); }
    STEP("SDL_Init(0)"); CHECK(SDL_Init(0), "SDL_Init(0)");
    STEP("SDL_SetError/GetError"); SDL_SetError("prueba %d", 7);
    CHECK(strcmp(SDL_GetError(), "prueba 7") == 0, "SDL_SetError/SDL_GetError");
    STEP("SDL_GetPlatform"); say("Plataforma: %s\n", SDL_GetPlatform());
    STEP("SDL_Quit"); SDL_Quit();
}
static void t_init(void) {
    STEP("SDL_Init(VIDEO)"); bool ok = SDL_Init(SDL_INIT_VIDEO);
    CHECK(ok, "SDL_Init(VIDEO)"); if (!ok) say("  %s\n", SDL_GetError());
    if (ok) { STEP("SDL_GetCurrentVideoDriver"); say("Driver de video: %s\n", SDL_GetCurrentVideoDriver()); }
    STEP("SDL_Quit"); SDL_Quit();
}
static void t_renderer(void) {
    STEP("SDL_Init(VIDEO)"); if (!SDL_Init(SDL_INIT_VIDEO)) { CHECK(0, "SDL_Init"); return; }
    STEP("SDL_CreateWindow"); SDL_Window *w = SDL_CreateWindow("T3", 1280, 720, 0);
    CHECK(w != NULL, "SDL_CreateWindow");
    STEP("SDL_CreateRenderer"); SDL_Renderer *r = w ? SDL_CreateRenderer(w, NULL) : NULL;
    CHECK(r != NULL, "SDL_CreateRenderer");
    Uint64 t0 = SDL_GetTicks();
    for (int i = 0; r && SDL_GetTicks() - t0 < 6000; i++) {   /* 2 s por color: rojo, verde, azul */
        if (i == 0) STEP("primer frame");
        int k = (int) ((SDL_GetTicks() - t0) / 2000); SDL_SetRenderDrawColor(r, k == 0 ? 255 : 0, k == 1 ? 255 : 0, k == 2 ? 255 : 0, 255);
        SDL_RenderClear(r); SDL_RenderPresent(r); pump(); SDL_Delay(16);
    }
    STEP("destroy renderer/window"); if (r) SDL_DestroyRenderer(r); if (w) SDL_DestroyWindow(w);
    STEP("SDL_Quit"); SDL_Quit();
}
static void t_gpu(void) {
    STEP("SDL_Init(VIDEO)"); if (!SDL_Init(SDL_INIT_VIDEO)) { CHECK(0, "SDL_Init"); return; }
    STEP("SDL_CreateGPUDevice"); SDL_GPUDevice *dev = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, false, NULL);
    CHECK(dev != NULL, "SDL_CreateGPUDevice"); if (!dev) say("  %s\n", SDL_GetError());
    STEP("SDL_CreateWindow"); SDL_Window *w = SDL_CreateWindow("T4", 1280, 720, 0);
    CHECK(w != NULL, "SDL_CreateWindow");
    STEP("SDL_ClaimWindowForGPUDevice"); bool cl = dev && w && SDL_ClaimWindowForGPUDevice(dev, w);
    CHECK(cl, "SDL_ClaimWindowForGPUDevice"); if (dev && w && !cl) say("  %s\n", SDL_GetError());
    Uint64 t_start = SDL_GetTicks();
    for (int i = 0; cl && SDL_GetTicks() - t_start < 8000; i++) {   /* 2 s por color: rojo, magenta, cian; luego blanco */
        int tr = (i < 2);
        if (i % 15 == 0 && i >= 2) { char fb[48]; snprintf(fb, sizeof fb, "frame GPU numero %d", i); STEP(fb); }
        if (tr) STEP("frame GPU: SDL_AcquireGPUCommandBuffer");
        int k = (int) ((SDL_GetTicks() - t_start) / 2000);   /* 0 rojo, 1 magenta, 2 cian, 3 blanco */
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(dev); SDL_GPUTexture *sc = NULL;
        if (tr) STEP("frame GPU: SDL_WaitAndAcquireGPUSwapchainTexture");
        bool got = cb && SDL_WaitAndAcquireGPUSwapchainTexture(cb, w, &sc, NULL, NULL) && sc;
        if (got) {
            SDL_GPUColorTargetInfo ct; SDL_zero(ct);
            ct.texture = sc; ct.load_op = SDL_GPU_LOADOP_CLEAR; ct.store_op = SDL_GPU_STOREOP_STORE;
            ct.clear_color = (SDL_FColor){ k != 2 ? 1.f : 0.f, k >= 2 ? 1.f : 0.f, k != 0 ? 1.f : 0.f, 1.f };
            if (tr) STEP("frame GPU: SDL_BeginGPURenderPass");
            SDL_GPURenderPass *rp = SDL_BeginGPURenderPass(cb, &ct, 1, NULL);
            if (tr) STEP("frame GPU: SDL_EndGPURenderPass");
            SDL_EndGPURenderPass(rp);
        } else if (tr) STEP("frame GPU: sin textura de swapchain");
        if (tr) STEP("frame GPU: SDL_SubmitGPUCommandBuffer");
        if (cb) SDL_SubmitGPUCommandBuffer(cb);
        if (tr) STEP("frame GPU: submit hecho");
        pump();
    }
    STEP("bucle GPU terminado");
    STEP("release/destroy"); if (cl) SDL_ReleaseWindowFromGPUDevice(dev, w);
    if (dev) SDL_DestroyGPUDevice(dev); if (w) SDL_DestroyWindow(w);
    STEP("SDL_Quit"); SDL_Quit();
}

int main(void) {
    STEP("main: inicio de la app");
#if TEST_ID == 1
    WHBProcInit();   /* sin vídeo SDL: ProcUI lo lleva WHB */
    STEP("WHBProcInit ok");
#endif
#if TEST_ID == 1
    t_basico();
#elif TEST_ID == 2
    t_init();
#elif TEST_ID == 3
    t_renderer();
#else
    t_gpu();
#endif
    STEP("terminado");
#if TEST_ID == 1
    /* T1 (sin vídeo SDL): informe en pantalla con la consola de wut; ProcUI lo lleva WHB. */
    WHBLogConsoleInit();
    WHBLogPrintf("== Prueba %s del modulo SDL3 ==", TEST_NAME);
    WHBLogPrintf("%s", fails ? "RESULTADO: HAY FALLOS" : "RESULTADO: TODO OK");
    char *l = report; for (char *q; (q = strchr(l, '\n')); l = q + 1) { *q = 0; WHBLogPrintf("%s", l); *q = '\n'; }
    WHBLogPrintf("(traza en sd:/sdl3_trace.txt) - se cierra en 25 s");
    for (int i = 0; i < 25 * 20 && WHBProcIsRunning(); i++) { WHBLogConsoleDraw(); OSSleepTicks(OSMillisecondsToTicks(50)); }
    /* Salida normal de una app: pedir el menú y atender ProcUI hasta EXITING (WHBProcIsRunning lo hace). La consola sigue
     * viva mientras tanto: sus callbacks de ProcUI liberan y recuperan MEM1/bucket, y liberarla antes bloqueaba la salida (comprobado en consola, también con SDL estático). */
    if (WHBProcIsRunning()) {
        SYSLaunchMenu();
        while (WHBProcIsRunning()) { WHBLogConsoleDraw(); }
    }
    WHBLogConsoleFree();
    WHBProcShutdown();
#else
    /* T2-T4: salida normal de una app SDL (la gestiona atexit de SDL). El resultado está en la traza. */
    STEP(fails ? "RESULTADO: HAY FALLOS" : "RESULTADO: TODO OK");
#endif
    return fails;
}
