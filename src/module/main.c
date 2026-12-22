/* Módulo de Aroma "SDL3 para Wii U": SDL 3.4.19 (port wut) + backend SDL_gpu->GX2 (external/SDL/src/gpu/gx2, ya dentro de libSDL3.a).
 * Exporta la API pública de SDL3 (exports_gen.c, generado por tools/gen-sdl3-exports.sh).
 * Las apps lo enlazan con la librería de importación (src/module/import, ver docs/MODULE_INTERNALS.md). */
#include <wums.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <stdbool.h>

WUMS_MODULE_EXPORT_NAME("homebrew_sdl3");
WUMS_MODULE_AUTHOR("N3koSempai");
WUMS_MODULE_VERSION("1.0.2");
WUMS_MODULE_LICENSE("GPL-3.0-or-later (SDL and the driver: zlib)");
WUMS_MODULE_DESCRIPTION("SDL3 3.4.19 with an SDL_gpu driver on top of GX2");

WUMS_USE_WUT_DEVOPTAB();

/* ---- Memoria -----------------------------------------------------------------------------------------------------
 * WUMSLoader redirige MEMAllocFromDefaultHeap* de los módulos a un heap propio de ~6 MB compartido por todos los módulos, y
 * un fallo de reserva es OSFatal. SDL y el driver necesitan decenas de MB (anillo de uniforms de 24 MB, texturas...).
 * Lo del módulo en general (wut, newlib, hooks) se queda en ese heap, que es lo que funciona. Pero las reservas de SDL
 * (SDL_malloc y todo lo que cuelga de ella) y las del driver (GX2D_Alloc) salen del heap por defecto DE LA APP: la librería de
 * importación nos pasa, en la primera llamada, las funciones MEMAllocFromDefaultHeapEx / MEMFreeToDefaultHeap que la propia
 * app tiene importadas de coreinit (así no dependemos de cómo cambian esas variables entre apps). */
extern bool SDL_SetMemoryFunctions(void *(*m)(size_t), void *(*c)(size_t, size_t), void *(*r)(void *, size_t), void (*f)(void *));
extern void *(*gx2d_ext_alloc)(uint32_t size, int32_t align);   /* external/SDL/src/gpu/gx2/gx2_device.c */
extern void (*gx2d_ext_free)(void *p);

static void *(*s_app_alloc)(uint32_t, int32_t);
static void (*s_app_free)(void *);

#define HDR 16
static void *app_malloc(size_t n) {
    uint8_t *p = (uint8_t *) s_app_alloc((uint32_t) (n + HDR), 16);
    if (!p) return NULL;
    *(size_t *) p = n;
    return p + HDR;
}
static void app_free_w(void *q) { if (q) s_app_free((uint8_t *) q - HDR); }
static void *app_calloc(size_t a, size_t b) {
    void *p = app_malloc(a * b);
    if (p) memset(p, 0, a * b);
    return p;
}
static void *app_realloc(void *q, size_t n) {
    if (!q) return app_malloc(n);
    size_t old = *(size_t *) ((uint8_t *) q - HDR);
    void *p = app_malloc(n);
    if (p) { memcpy(p, q, old < n ? old : n); app_free_w(q); }
    return p;
}
static void *gx_alloc(uint32_t size, int32_t align) { return s_app_alloc(size, align); }
static void gx_free(void *p) { if (p) s_app_free(p); }

/* La librería de importación lo llama una vez por app, antes de cualquier otra función SDL. */
int homebrew_sdl3_set_heap(void *(*alloc_ex)(uint32_t, int32_t), void (*free_fn)(void *)) {
    s_app_alloc = alloc_ex;
    s_app_free = free_fn;
    gx2d_ext_alloc = gx_alloc;
    gx2d_ext_free = gx_free;
    return SDL_SetMemoryFunctions(app_malloc, app_calloc, app_realloc, app_free_w) ? 0 : -1;
}
WUMS_EXPORT_FUNCTION(homebrew_sdl3_set_heap);

/* ---- memalign/free de SDL y del driver ---------------------------------------------------------------------------
 * SDL reserva con memalign() de libc (no con SDL_malloc) todo lo que lee la GPU: buffer de comandos de GX2, contextos, shaders
 * del renderer 2D, vértices, texturas... En un módulo, memalign sale del heap pequeño de los módulos, que la GPU no puede usar.
 * tools/isolate-object.sh renombra memalign/free SOLO en los objetos de SDL y del driver a estas dos funciones: el resto del módulo
 * (wut: devoptab, reent, malloc) sigue con su heap. Antes era un --wrap global, que también desviaba al heap de la app las
 * estructuras de archivos y el reent del propio módulo: eso bloqueaba la salida de las apps (docs/MODULE_INTERNALS.md, lesson 1).
 * free decide por dirección (el heap de la app está en 0x10000000-0x50000000; el de los módulos, fuera). */
#include <malloc.h>
void *sdl3_app_memalign(size_t align, size_t size) {
    if (s_app_alloc) return s_app_alloc((uint32_t) size, (int32_t) (align < 4 ? 4 : align));
    return memalign(align, size);
}
void sdl3_app_free(void *p) {
    if (!p) return;
    if ((uintptr_t) p >= 0x10000000u && (uintptr_t) p < 0x50000000u && s_app_free) s_app_free(p);
    else free(p);
}

/* Al empezar cada app, nada de la app anterior: sin heap de app hasta que la nueva llame a homebrew_sdl3_set_heap. */
typedef void *(*sdl3_malloc_fn)(size_t);
typedef void *(*sdl3_calloc_fn)(size_t, size_t);
typedef void *(*sdl3_realloc_fn)(void *, size_t);
typedef void (*sdl3_free_fn)(void *);
extern void SDL_GetOriginalMemoryFunctions(sdl3_malloc_fn *, sdl3_calloc_fn *, sdl3_realloc_fn *, sdl3_free_fn *);
static void heap_reset(void) {
    sdl3_malloc_fn m; sdl3_calloc_fn c; sdl3_realloc_fn r; sdl3_free_fn f;
    s_app_alloc = NULL;
    s_app_free = NULL;
    gx2d_ext_alloc = NULL;
    gx2d_ext_free = NULL;
    SDL_GetOriginalMemoryFunctions(&m, &c, &r, &f);
    SDL_SetMemoryFunctions((void *(*)(size_t)) m, (void *(*)(size_t, size_t)) c, (void *(*)(void *, size_t)) r, (void (*)(void *)) f);
}

/* ---- atexit de SDL ----------------------------------------------------------------------------------------------
 * SDL registra con atexit() el cierre de ProcUI (WIIU_AtExit), pero el proceso que termina es la app, no el módulo.
 * tools/isolate-object.sh renombra atexit a sdl3_app_atexit SOLO en los objetos de SDL y del driver: van a esta lista, y la
 * librería de importación la ejecuta al final de la app (homebrew_sdl3_run_atexit). La lista de atexit del propio módulo (su
 * __fini, wut) no se toca: ejecutarla en cada app corría los destructores de un módulo que sigue vivo. */
#define SDL3_MAX_ATEXIT 8
static void (*s_atexit_fns[SDL3_MAX_ATEXIT])(void);
static int s_atexit_count;
int sdl3_app_atexit(void (*fn)(void)) {
    if (!fn || s_atexit_count >= SDL3_MAX_ATEXIT) return -1;
    s_atexit_fns[s_atexit_count++] = fn;
    return 0;
}
int homebrew_sdl3_run_atexit(void) {
    while (s_atexit_count > 0) {   /* orden inverso, como atexit */
        void (*fn)(void) = s_atexit_fns[--s_atexit_count];
        s_atexit_fns[s_atexit_count] = NULL;
        fn();
    }
    return 0;
}
WUMS_EXPORT_FUNCTION(homebrew_sdl3_run_atexit);

/* ---- Estado global de SDL ---------------------------------------------------------------------------------------
 * SDL guarda su estado (ProcUI iniciado, callbacks registrados, listas, hints...) en variables estáticas y asume que viven lo
 * que dura el proceso. Un módulo vive más que las apps, así que al empezar cada app ponemos a cero el .bss de SDL y del driver
 * (sección sdl3_isob, la crea tools/isolate-object.sh): es su valor inicial y no depende de relocaciones.
 * NO se restaura .data: guarda punteros que WUMSLoader relocaliza. */
extern char __start_sdl3_isob[], __stop_sdl3_isob[];

WUMS_INITIALIZE() {
}

WUMS_APPLICATION_STARTS() {
#ifdef SDL3_MODULE_DIAG
    { extern void homebrew_sdl3_diag_mark_main(void); homebrew_sdl3_diag_mark_main(); }
#endif
    memset(__start_sdl3_isob, 0, (size_t) (__stop_sdl3_isob - __start_sdl3_isob));
    heap_reset();
    memset(s_atexit_fns, 0, sizeof(s_atexit_fns));   /* lo que una app no ejecutó no pasa a la siguiente */
    s_atexit_count = 0;
}

/* Versión de la ABI del módulo (para que la librería de importación compruebe compatibilidad). */
int homebrew_sdl3_abi_version(void) { return 1; }
WUMS_EXPORT_FUNCTION(homebrew_sdl3_abi_version);

/* ---- Diagnosis build only (make DIAG=1) --------------------------------------------------------------------------
 * Traces the OS thread calls that SDL's Wii U audio driver makes when it opens the device (it runs AX setup on a helper thread
 * pinned to core 1 and joins it), and, when a join takes too long, dumps where the joined thread is stopped.
 * File I/O only from the application's main thread; other threads would risk the very hang being investigated. */
#ifdef SDL3_MODULE_DIAG
#include <coreinit/thread.h>
#include <coreinit/time.h>
#include <coreinit/memorymap.h>
#include <stdio.h>
#include <stdarg.h>

static OSThread *s_diag_main;

static int s_diag_busy;
static int s_diag_on;   /* set while SDL_OpenAudioDeviceStream runs */
static void diag_trace(const char *fmt, ...) {
    if (OSGetCurrentThread() != s_diag_main || s_diag_busy) return;   /* fopen itself allocates: do not trace our own tracing */
    s_diag_busy = 1;
    char b[400]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    FILE *f = fopen("fs:/vol/external01/sdl3_trace.txt", "a");
    if (f) { fprintf(f, "[module] %s\n", b); fclose(f); }
    s_diag_busy = 0;
}
#define DG(...) do { if (s_diag_on) diag_trace(__VA_ARGS__); } while (0)

extern BOOL __real_OSCreateThread(OSThread *, OSThreadEntryPointFn, int32_t, char *, void *, uint32_t, int32_t, OSThreadAttributes);
BOOL __wrap_OSCreateThread(OSThread *t, OSThreadEntryPointFn entry, int32_t argc, char *argv, void *stack, uint32_t size, int32_t prio, OSThreadAttributes attr) {
    DG("OSCreateThread: about to call (thread=%p entry=%p affinity 0x%x)", (void *) t, (void *) entry, (unsigned) attr);
    BOOL r = __real_OSCreateThread(t, entry, argc, argv, stack, size, prio, attr);
    diag_trace("OSCreateThread thread=%p entry=%p stack_top=%p size=%u prio=%d attr=0x%x -> %d", (void *) t, (void *) entry, stack, (unsigned) size, (int) prio, (unsigned) attr, (int) r);
    return r;
}

extern BOOL __real_OSJoinThread(OSThread *, int *);
BOOL __wrap_OSJoinThread(OSThread *t, int *result) {
    diag_trace("OSJoinThread: waiting for %p (state %u, affinity 0x%x)", (void *) t, (unsigned) t->state, (unsigned) OSGetThreadAffinity(t));
    for (int k = 0; k < 30 && !OSIsThreadTerminated(t); k++) OSSleepTicks(OSMillisecondsToTicks(100));
    if (!OSIsThreadTerminated(t)) {
        /* Still alive after 3 s: where is it? PC/LR and the chain of stack frames. */
        char c[200]; int n = 0;
        uint32_t sp = t->context.gpr[1];
        for (int i = 0; i < 8 && sp > 0x10000000u && sp < 0xF0000000u && (sp & 3) == 0; i++) {
            uint32_t back = *(uint32_t *) sp;
            uint32_t ret = back ? *(uint32_t *) (back + 4) : 0;
            n += snprintf(c + n, sizeof c - n, "%08X ", (unsigned) ret);
            if (!back || back <= sp) break;
            sp = back;
        }
        diag_trace("OSJoinThread: thread %p STILL RUNNING after 3 s: state=%u susp=%d mutex=%p queue=%p pc=%08X lr=%08X sp=%08X frames: %s",
                   (void *) t, (unsigned) t->state, (int) t->suspendCounter, (void *) t->mutex, (void *) t->queue,
                   (unsigned) t->context.srr0, (unsigned) t->context.lr, (unsigned) t->context.gpr[1], c);
        diag_trace("module code starts at %p (homebrew_sdl3_abi_version)", (void *) &homebrew_sdl3_abi_version);
    }
    BOOL r = __real_OSJoinThread(t, result);
    diag_trace("OSJoinThread: returned %d (thread result %d)", (int) r, result ? *result : -1);
    return r;
}

extern uint32_t __real_OSEffectiveToPhysical(uint32_t);
uint32_t __wrap_OSEffectiveToPhysical(uint32_t a) {
    static int n;
    uint32_t p = __real_OSEffectiveToPhysical(a);
    if (n < 8) { n++; diag_trace("OSEffectiveToPhysical(0x%08X) = 0x%08X", (unsigned) a, (unsigned) p); }
    return p;
}

#include <coreinit/event.h>
#include <coreinit/memdefaultheap.h>
#include <SDL3/SDL.h>

extern SDL_AudioStream *__real_SDL_OpenAudioDeviceStream(SDL_AudioDeviceID, const SDL_AudioSpec *, SDL_AudioStreamCallback, void *);
SDL_AudioStream *__wrap_SDL_OpenAudioDeviceStream(SDL_AudioDeviceID id, const SDL_AudioSpec *spec, SDL_AudioStreamCallback cb, void *ud) {
    s_diag_on = 1;
    DG("SDL_OpenAudioDeviceStream: enter");
    SDL_AudioStream *r = __real_SDL_OpenAudioDeviceStream(id, spec, cb, ud);
    DG("SDL_OpenAudioDeviceStream: returned %p", (void *) r);
    s_diag_on = 0;
    return r;
}

extern void *__real_SDL_calloc(size_t, size_t);
void *__wrap_SDL_calloc(size_t n, size_t sz) {
    DG("SDL_calloc(%u, %u): before", (unsigned) n, (unsigned) sz);
    void *p = __real_SDL_calloc(n, sz);
    DG("SDL_calloc -> %p", p);
    return p;
}

extern void *__real_SDL_aligned_alloc(size_t, size_t);
void *__wrap_SDL_aligned_alloc(size_t a, size_t sz) {
    DG("SDL_aligned_alloc(align %u, size %u): before", (unsigned) a, (unsigned) sz);
    void *p = __real_SDL_aligned_alloc(a, sz);
    DG("SDL_aligned_alloc -> %p", p);
    return p;
}

/* NOTE: MEMAllocFromDefaultHeapEx is NOT wrapped: in wut it is a VARIABLE holding a function pointer, not a function. --wrap on a
 * variable makes every read of it load the first word of the wrapper's code as a pointer and jump to garbage: the module crashes
 * the first time it allocates, i.e. while Aroma boots. tools/check-module-wraps.sh refuses a build that wraps a data symbol. */

extern OSThreadAttributes __real_OSGetThreadAffinity(OSThread *);
OSThreadAttributes __wrap_OSGetThreadAffinity(OSThread *t) {
    OSThreadAttributes a = __real_OSGetThreadAffinity(t);
    DG("OSGetThreadAffinity(%p) = 0x%x", (void *) t, (unsigned) a);
    return a;
}

extern int32_t __real_OSResumeThread(OSThread *);
int32_t __wrap_OSResumeThread(OSThread *t) {
    DG("OSResumeThread(%p): before", (void *) t);
    int32_t r = __real_OSResumeThread(t);
    DG("OSResumeThread -> %d", (int) r);
    return r;
}

extern void __real_OSInitEvent(OSEvent *, BOOL, OSEventMode);
void __wrap_OSInitEvent(OSEvent *e, BOOL v, OSEventMode m) { DG("OSInitEvent(%p)", (void *) e); __real_OSInitEvent(e, v, m); }

extern void __real_SDL_UpdatedAudioDeviceFormat(void *);
void __wrap_SDL_UpdatedAudioDeviceFormat(void *d) {
    DG("SDL_UpdatedAudioDeviceFormat: before");
    __real_SDL_UpdatedAudioDeviceFormat(d);
    DG("SDL_UpdatedAudioDeviceFormat: after");
}

#include <sndcore2/core.h>
/* AX calls made by the audio driver's InitAX (it runs on the application's main thread when that thread is already on core 1). */
extern BOOL __real_AXIsInit(void);
BOOL __wrap_AXIsInit(void) { DG("AXIsInit: before"); BOOL r = __real_AXIsInit(); DG("AXIsInit -> %d", (int) r); return r; }
extern void __real_AXInitWithParams(AXInitParams *);
void __wrap_AXInitWithParams(AXInitParams *p) {
    DG("AXInitWithParams: before (renderer %d pipeline %d)", (int) p->renderer, (int) p->pipeline);
    __real_AXInitWithParams(p);
    DG("AXInitWithParams: after");
}
extern uint32_t __real_AXGetInputSamplesPerSec(void);
uint32_t __wrap_AXGetInputSamplesPerSec(void) { DG("AXGetInputSamplesPerSec: before"); uint32_t r = __real_AXGetInputSamplesPerSec(); DG("AXGetInputSamplesPerSec -> %u", (unsigned) r); return r; }
extern uint32_t __real_AXGetInputSamplesPerFrame(void);
uint32_t __wrap_AXGetInputSamplesPerFrame(void) { DG("AXGetInputSamplesPerFrame: before"); uint32_t r = __real_AXGetInputSamplesPerFrame(); DG("AXGetInputSamplesPerFrame -> %u", (unsigned) r); return r; }

/* The audio-open sequence starts on the thread that runs the application: remember it when each application starts. */
void homebrew_sdl3_diag_mark_main(void) { s_diag_main = OSGetCurrentThread(); }
#endif
