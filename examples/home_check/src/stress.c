/* GPU calls from four threads, one fixed to each core and one that the system moves between them, that never stop while the HOME menu is opened and closed. Each thread uploads a
 * new value to its texture, now and then downloads it in the same command buffer, and checks that it gets that value back:
 * a call that is lost, runs out of order or reaches GX2 at the wrong time shows up as a wrong value, a fence that never
 * signals or a hang. The core 2 thread also updates a 1280x720 texture, like a video: without merging, a few seconds in the
 * HOME menu would take all the memory.
 *
 * Everything starts little by little, a stage every 7 seconds: the thread without a core only uploads, then it also downloads,
 * creates textures, uploads to them; then the core 1 thread, the core 0 one, the core 2 one and its big texture. The screen is GRAY until everything
 * runs (63 seconds, failures or not), then BLUE until the first return from HOME, then GREEN (no failures) or RED. Open HOME and go back five times, some of them quickly and one
 * after ten seconds or more, then close the application from the HOME menu.
 * Results go to sd:/home_stress.txt. A watchdog writes sd:/home_stress_trace.txt: a line every second, and where every thread is
 * when the main one stops. A CPU exception goes to the same file and to the screen. */
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <coreinit/core.h>
#include <coreinit/debug.h>
#include <coreinit/exception.h>
#include <coreinit/foreground.h>
#include <coreinit/mutex.h>
#include <coreinit/thread.h>
#include <proc_ui/procui.h>
#include <fcntl.h>
#include <malloc.h>
#include <stdio.h>
#include <unistd.h>

#define LOG_FILE "fs:/vol/external01/home_stress.txt"
#define SIZE   64
#define BYTES  (SIZE * SIZE * 4)
#define BIG_W  1280
#define BIG_H  720
#ifndef STAGE_MS
#define STAGE_MS 7000
#endif
#define LAST_STAGE 9
#define WORKERS 4
#define ANY 3   /* the worker without a core, as every thread of SDL_CreateThread() */

typedef struct
{
    int core;
    SDL_GPUTexture *tex, *big;
    SDL_GPUTransferBuffer *up, *down, *big_up, *big_down;
    SDL_GPUFence *fence;
    Uint32 expected, value;
    bool big_checked;
    OSThread *thread;
    SDL_AtomicInt uploads, checked, away_uploads;
} Worker;

static SDL_GPUDevice *dev;
static SDL_AtomicInt failures, away, stop, frames, slowest, stage, use_big;
static Worker workers[WORKERS];

/* Messages of the threads, and of the instrumented build of the driver (which is not in the tree): the watchdog writes them. */
#define MESSAGES 256
static char messages[MESSAGES][256];
static SDL_AtomicInt message_count;
const char *volatile gx2d_diag_op[3] = {"-", "-", "-"};

void gx2d_diag(const char *fmt, ...)
{
    const int i = SDL_AddAtomicInt(&message_count, 1);
    if (i < MESSAGES) {
        char line[256];
        va_list ap;
        va_start(ap, fmt);
        const int n = SDL_snprintf(line, sizeof(line), "%u ms: ", (unsigned)SDL_GetTicks());
        SDL_vsnprintf(line + n, sizeof(line) - n, fmt, ap);
        va_end(ap);
        SDL_memcpy(messages[i] + 1, line + 1, sizeof(line) - 1);
        SDL_MemoryBarrierRelease();
        messages[i][0] = line[0];
    }
}

static void note(const char *fmt, ...)
{
    FILE *f = fopen(LOG_FILE, "a");
    if (f) {
        va_list ap;
        va_start(ap, fmt);
        fprintf(f, "%llu ms: ", (unsigned long long)SDL_GetTicks());
        vfprintf(f, fmt, ap);
        fputc('\n', f);
        va_end(ap);
        fclose(f);
    }
}

static void fail(const char *what, int core, Uint32 got, Uint32 expected)
{
    if (SDL_AddAtomicInt(&failures, 1) < 40) {
        gx2d_diag("FAIL core %d: %s (got %08x, expected %08x) %s", core, what, (unsigned)got, (unsigned)expected, SDL_GetError());
    }
}

static void SDLCALL to_file(void *u, int category, SDL_LogPriority priority, const char *msg)
{
    static SDL_AtomicInt lines;
    (void)u;
    (void)category;
    if (priority >= SDL_LOG_PRIORITY_WARN && SDL_AddAtomicInt(&lines, 1) < 40) {
        gx2d_diag("log: %s", msg);
    }
}

static void save_callback(void)
{
    OSSavesDone_ReadyToRelease();
}

/* Before the callback of SDL: when the console gives the foreground back. */
static uint32_t acquire_begins(void *context)
{
    (void)context;
    gx2d_diag("acquire begins");
    return 0;
}

static uint32_t release_callback(void *context)
{
    (void)context;
    SDL_SetAtomicInt(&away, 1);
    gx2d_diag("release done");
    return 0;
}

static uint32_t acquire_callback(void *context)
{
    (void)context;
    SDL_SetAtomicInt(&away, 0);
    gx2d_diag("acquire done");
    return 0;
}

static SDL_GPUTexture *texture(Uint32 w, Uint32 h)
{
    SDL_GPUTextureCreateInfo ti;
    SDL_zero(ti);
    ti.type = SDL_GPU_TEXTURETYPE_2D;
    ti.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    ti.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    ti.width = w;
    ti.height = h;
    ti.layer_count_or_depth = 1;
    ti.num_levels = 1;
    return SDL_CreateGPUTexture(dev, &ti);
}

static SDL_GPUTransferBuffer *transfer(SDL_GPUTransferBufferUsage usage, Uint32 size)
{
    SDL_GPUTransferBufferCreateInfo ci = {usage, size, 0};
    return SDL_CreateGPUTransferBuffer(dev, &ci);
}

static void upload(SDL_GPUCopyPass *cp, SDL_GPUTransferBuffer *tb, SDL_GPUTexture *t, Uint32 w, Uint32 h, Uint32 value)
{
    SDL_memset4(SDL_MapGPUTransferBuffer(dev, tb, false), value, w * h);
    SDL_UnmapGPUTransferBuffer(dev, tb);
    SDL_GPUTextureTransferInfo from = {tb, 0, w, h};
    SDL_GPUTextureRegion to = {t, 0, 0, 0, 0, 0, w, h, 1};
    SDL_UploadToGPUTexture(cp, &from, &to, false);
}

static void download(SDL_GPUCopyPass *cp, SDL_GPUTexture *t, Uint32 w, Uint32 h, SDL_GPUTransferBuffer *tb)
{
    SDL_GPUTextureRegion from = {t, 0, 0, 0, 0, 0, w, h, 1};
    SDL_GPUTextureTransferInfo to = {tb, 0, w, h};
    SDL_DownloadFromGPUTexture(cp, &from, &to);
}

static void compare(Worker *w, SDL_GPUTransferBuffer *tb, Uint32 pixels, const char *what)
{
    const Uint32 *p = (const Uint32 *)SDL_MapGPUTransferBuffer(dev, tb, false);
    if (p[0] != w->expected || p[pixels - 1] != w->expected) {
        fail(what, w->core, p[0] != w->expected ? p[0] : p[pixels - 1], w->expected);
    }
    SDL_UnmapGPUTransferBuffer(dev, tb);
}

/* Looks at the download in progress, if there is one and it has finished. */
static void collect(Worker *w)
{
    if (!w->fence || !SDL_QueryGPUFence(dev, w->fence)) {
        return;
    }
    if (!SDL_WaitForGPUFences(dev, true, &w->fence, 1)) {
        fail("the download failed", w->core, 0, 0);
    } else {
        compare(w, w->down, SIZE * SIZE, "wrong value");
        if (w->big_checked) {
            compare(w, w->big_down, BIG_W * BIG_H, "wrong value in the big texture");
        }
        SDL_AddAtomicInt(&w->checked, 1);
    }
    SDL_ReleaseGPUFence(dev, w->fence);
    w->fence = NULL;
}

static int SDLCALL worker(void *u)
{
    Worker *w = (Worker *)u;
    w->thread = OSGetCurrentThread();
    while (!SDL_GetAtomicInt(&stop)) {
        collect(w);
        const bool big = w->big && SDL_GetAtomicInt(&use_big);
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(dev);
        if (!cb) {
            fail("no command buffer", w->core, 0, 0);
            SDL_Delay(100);
            continue;
        }
        const Uint32 value = ((Uint32)(w->core + 1) << 24) | (++w->value & 0xFFFFFF);
        SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
        upload(cp, w->up, w->tex, SIZE, SIZE, value);
        if (big) {
            upload(cp, w->big_up, w->big, BIG_W, BIG_H, value);
        }
        const int now = SDL_GetAtomicInt(&stage);
        const bool check = now >= 2 && !w->fence && w->value % 4 == 0;
        if (check) {
            download(cp, w->tex, SIZE, SIZE, w->down);
            if (big) {
                download(cp, w->big, BIG_W, BIG_H, w->big_down);
            }
        }
        /* a texture that is released with its work queued */
        SDL_GPUTexture *t = now >= 3 ? texture(SIZE, SIZE) : NULL;
        if (t) {
            if (now >= 4) {
                upload(cp, w->up, t, SIZE, SIZE, value);
            }
            SDL_ReleaseGPUTexture(dev, t);
        } else if (now >= 3) {
            fail("no texture", w->core, 0, 0);
        }
        SDL_EndGPUCopyPass(cp);
        if (check) {
            w->expected = value;
            w->big_checked = big;
            w->fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cb);
        } else {
            SDL_SubmitGPUCommandBuffer(cb);
        }
        SDL_AddAtomicInt(&w->uploads, 1);
        if (SDL_GetAtomicInt(&away)) {
            SDL_AddAtomicInt(&w->away_uploads, 1);
        }
        SDL_DelayNS(big ? 2000000 : 500000);
    }
    return 0;
}

static int fixed_worker(int argc, void *argv)
{
    (void)argc;
    return worker(argv);
}

static void clear(SDL_GPUCommandBuffer *cb, SDL_GPUTexture *t, float r, float g, float b)
{
    SDL_GPUColorTargetInfo ct;
    SDL_zero(ct);
    ct.texture = t;
    ct.clear_color = (SDL_FColor){r, g, b, 1.0f};
    ct.load_op = SDL_GPU_LOADOP_CLEAR;
    ct.store_op = SDL_GPU_STOREOP_STORE;
    SDL_EndGPURenderPass(SDL_BeginGPURenderPass(cb, &ct, 1, NULL));
}

static void report(const char *when)
{
    for (int i = 0; i < WORKERS; i++) {
        Worker *w = &workers[i];
        note("%s: core %d: %d uploads (%d in the background), %d checked", when, w->core, SDL_GetAtomicInt(&w->uploads),
             SDL_GetAtomicInt(&w->away_uploads), SDL_GetAtomicInt(&w->checked));
    }
    note("%s: %d failures, %u KB in use", when, SDL_GetAtomicInt(&failures), (unsigned)(mallinfo().uordblks / 1024));
}

/* ---------- the watchdog ---------- */

#define TRACE_FILE "fs:/vol/external01/home_stress_trace.txt"
static int trace_fd = -1;
static OSThread *main_thread, watch_thread;
static uint8_t watch_stack[64 * 1024] __attribute__((aligned(16)));

/* Nothing here allocates: the thread that is stuck may hold the lock of malloc. */
static void trace(const char *fmt, ...)
{
    static char line[512];
    va_list ap;
    va_start(ap, fmt);
    int n = SDL_vsnprintf(line, sizeof(line) - 1, fmt, ap);
    va_end(ap);
    n = SDL_min(n, (int)sizeof(line) - 2);
    line[n++] = '\n';
    write(trace_fd, line, n);
    fsync(trace_fd);
}

static void trace_thread(const char *name, OSThread *t)
{
    if (!t) {
        return;
    }
    const OSMutex *m = t->mutex;
    trace("  %s %p: state %d suspend %d prio %d pc %08x lr %08x waits for mutex %p of %p, queue %p", name, (void *)t, (int)t->state,
          (int)t->suspendCounter, (int)t->priority, (unsigned)t->context.srr0, (unsigned)t->context.lr, (void *)m,
          m ? (void *)m->owner : NULL, (void *)t->queue);
    for (const OSMutex *o = t->mutexQueue.head; o; o = o->link.next) {
        trace("    owns mutex %p, count %d", (void *)o, (int)o->count);
        if (o == t->mutexQueue.tail) {
            break;
        }
    }
    Uint32 addr[16];
    int n = 0;
    addr[n++] = t->context.srr0;
    addr[n++] = t->context.lr;
    Uint32 sp = t->context.gpr[1];
    while (n < 16 && sp > (Uint32)t->stackEnd && sp < (Uint32)t->stackStart - 8 && !(sp & 3)) {
        const Uint32 up = *(const Uint32 *)sp;
        if (up <= sp || up >= (Uint32)t->stackStart - 8 || (up & 3)) {
            break;
        }
        addr[n++] = *(const Uint32 *)(up + 4);
        sp = up;
    }
    for (int i = 0; i < n; i++) {
        char symbol[96] = "";
        OSGetSymbolName(addr[i], symbol, sizeof(symbol));
        trace("    %08x %s", (unsigned)addr[i], symbol);
    }
}

int main(int argc, char **argv);

/* The first CPU exception. Its handler cannot write files: it leaves the thread asleep and the watchdog writes it down. */
static OSContext crash;
static OSThread *crash_thread;
static OSExceptionType crash_type;
static SDL_AtomicInt crashed;
static char crash_text[1024];

static void describe_crash(void)
{
    int n = SDL_snprintf(crash_text, sizeof(crash_text),
                         "EXCEPTION %d core %u thread %p (main %p, core 0 %p, core 1 %p, core 2 %p, any %p, watchdog %p)\n"
                         "stage %d pc %08x lr %08x ctr %08x msr %08x dar %08x dsisr %08x main() %08x\n", (int)crash_type,
                         (unsigned)crash.upir, (void *)crash_thread, (void *)main_thread, (void *)workers[0].thread,
                         (void *)workers[1].thread, (void *)workers[2].thread, (void *)workers[ANY].thread, (void *)&watch_thread, SDL_GetAtomicInt(&stage),
                         (unsigned)crash.srr0, (unsigned)crash.lr, (unsigned)crash.ctr, (unsigned)crash.srr1, (unsigned)crash.dar,
                         (unsigned)crash.dsisr, (unsigned)(uintptr_t)&main);
    for (int i = 0; i < 32; i++) {
        n += SDL_snprintf(crash_text + n, sizeof(crash_text) - n, "%08x%c", (unsigned)crash.gpr[i], i % 8 == 7 ? '\n' : ' ');
    }
    const Uint32 low = (Uint32)crash_thread->stackEnd, high = (Uint32)crash_thread->stackStart;
    Uint32 sp = crash.gpr[1];
    for (int i = 0; i < 12 && sp > low && sp < high - 8 && !(sp & 3); i++) {
        const Uint32 up = *(const Uint32 *)sp;
        if (up <= sp || up >= high - 8 || (up & 3)) {
            break;
        }
        n += SDL_snprintf(crash_text + n, sizeof(crash_text) - n, "%08x ", (unsigned)*(const Uint32 *)(up + 4));
        sp = up;
    }
}

static void write_crash(void)
{
    write(trace_fd, crash_text, SDL_strlen(crash_text));
    write(trace_fd, "\n", 1);
    fsync(trace_fd);
    close(trace_fd);
    OSFatal(crash_text);
}

static void after_crash(void)
{
    if (OSGetCurrentThread() == &watch_thread) {
        write_crash();
    }
    for (;;) {
        OSSleepTicks(OSMillisecondsToTicks(1000));
    }
}

static BOOL on_exception(OSContext *context, OSExceptionType type)
{
    if (SDL_AddAtomicInt(&crashed, 1) == 0) {
        crash = *context;
        crash_thread = OSGetCurrentThread();
        crash_type = type;
        describe_crash();
        if (!(context->srr1 & 0x8000)) {
            OSFatal(crash_text);   /* interrupts were disabled: the thread cannot sleep */
        }
        SDL_SetAtomicInt(&crashed, 1000);
    }
    context->srr0 = (Uint32)(uintptr_t)&after_crash;
    context->gpr[1] = ((Uint32)OSGetCurrentThread()->stackStart - 256) & ~15u;
    return TRUE;
}

static BOOL on_dsi(OSContext *c) { return on_exception(c, OS_EXCEPTION_TYPE_DSI); }
static BOOL on_isi(OSContext *c) { return on_exception(c, OS_EXCEPTION_TYPE_ISI); }
static BOOL on_program(OSContext *c) { return on_exception(c, OS_EXCEPTION_TYPE_PROGRAM); }
static BOOL on_alignment(OSContext *c) { return on_exception(c, OS_EXCEPTION_TYPE_ALIGNMENT); }

static int watch(int argc, void *argv)
{
    (void)argc;
    (void)argv;
    int last = -1, still = 0, dumps = 0;
    trace("main() is at %08x", (unsigned)(uintptr_t)&main);
    while (!SDL_GetAtomicInt(&stop)) {
        OSSleepTicks(OSMillisecondsToTicks(250));
        if (SDL_GetAtomicInt(&crashed) >= 1000) {
            write_crash();
        }
        static Uint64 last_watch;
        const Uint64 woke = SDL_GetTicks();
        if (last_watch && woke - last_watch > 600) {
            gx2d_diag("the watchdog did not run for %u ms", (unsigned)(woke - last_watch));
        }
        last_watch = woke;
        static int written;
        while (written < MESSAGES && messages[written][0]) {
            trace("%s", messages[written++]);
        }
        const int now = SDL_GetAtomicInt(&frames);
        trace("%u ms: stage %d away %d frames %d slowest %d ms uploads %d %d %d %d checked %d %d %d %d, in %s | %s | %s", (unsigned)SDL_GetTicks(),
              SDL_GetAtomicInt(&stage), SDL_GetAtomicInt(&away), now, SDL_SetAtomicInt(&slowest, 0),
              SDL_GetAtomicInt(&workers[0].uploads), SDL_GetAtomicInt(&workers[1].uploads), SDL_GetAtomicInt(&workers[2].uploads),
              SDL_GetAtomicInt(&workers[ANY].uploads),
              SDL_GetAtomicInt(&workers[0].checked), SDL_GetAtomicInt(&workers[1].checked), SDL_GetAtomicInt(&workers[2].checked),
              SDL_GetAtomicInt(&workers[ANY].checked),
              gx2d_diag_op[0], gx2d_diag_op[1], gx2d_diag_op[2]);
        still = now == last && !SDL_GetAtomicInt(&away) ? still + 1 : 0;
        last = now;
        if (still >= 8 && still % 4 == 0 && dumps < 8) {
            dumps++;
            trace("--- the main thread has not finished a frame for %d ms", still * 250);
            trace_thread("main", main_thread);
            trace_thread("core 0", workers[0].thread);
            trace_thread("core 1", workers[1].thread);
            trace_thread("core 2", workers[2].thread);
            trace_thread("any core", workers[ANY].thread);
        }
        /* on the card before the console is switched off; opening allocates, so it goes after everything is written */
        close(trace_fd);
        trace_fd = open(TRACE_FILE, O_WRONLY | O_CREAT | O_APPEND, 0666);
        if (SDL_GetTicks() - woke > 600) {
            gx2d_diag("writing the trace took %u ms", (unsigned)(SDL_GetTicks() - woke));
        }
    }
    return 0;
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    ProcUIInit(save_callback);
    SDL_SetLogOutputFunction(to_file, NULL);
    note("start");
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        note(SDL_GetError());
        return 1;
    }
    dev = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_PRIVATE, true, NULL);
    SDL_Window *win = SDL_CreateWindow("HOME stress", 1280, 720, 0);
    if (!dev || !win || !SDL_ClaimWindowForGPUDevice(dev, win)) {
        note(SDL_GetError());
        return 1;
    }
    ProcUIRegisterCallback(PROCUI_CALLBACK_ACQUIRE, acquire_begins, NULL, 0);
    ProcUIRegisterCallback(PROCUI_CALLBACK_RELEASE, release_callback, NULL, 200);
    ProcUIRegisterCallback(PROCUI_CALLBACK_ACQUIRE, acquire_callback, NULL, 200);

    SDL_Mutex *m = SDL_CreateMutex();
    const Uint64 t0 = SDL_GetTicksNS();
    for (int i = 0; i < 100000; i++) {
        SDL_LockMutex(m);
        SDL_UnlockMutex(m);
    }
    note("a lock and unlock takes %u ns", (unsigned)((SDL_GetTicksNS() - t0) / 100000));
    SDL_DestroyMutex(m);

    main_thread = OSGetCurrentThread();
    OSSetExceptionCallbackEx(OS_EXCEPTION_MODE_GLOBAL_ALL_CORES, OS_EXCEPTION_TYPE_DSI, on_dsi);
    OSSetExceptionCallbackEx(OS_EXCEPTION_MODE_GLOBAL_ALL_CORES, OS_EXCEPTION_TYPE_ISI, on_isi);
    OSSetExceptionCallbackEx(OS_EXCEPTION_MODE_GLOBAL_ALL_CORES, OS_EXCEPTION_TYPE_PROGRAM, on_program);
    OSSetExceptionCallbackEx(OS_EXCEPTION_MODE_GLOBAL_ALL_CORES, OS_EXCEPTION_TYPE_ALIGNMENT, on_alignment);
    trace_fd = open(TRACE_FILE, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (trace_fd < 0 || !OSCreateThread(&watch_thread, watch, 0, NULL, watch_stack + sizeof(watch_stack), sizeof(watch_stack), 4,
                                        OS_THREAD_ATTRIB_AFFINITY_CPU2)) {
        note("no watchdog");
        return 1;
    }
    OSResumeThread(&watch_thread);

    SDL_Thread *any = NULL;
    static OSThread fixed[3];
    static uint8_t stacks[3][64 * 1024] __attribute__((aligned(16)));
    bool running[3] = {false, false, false};
    trace("main thread: core %u, affinity %x", (unsigned)OSGetCoreId(), (unsigned)OSGetThreadAffinity(main_thread));
    for (int i = 0; i < WORKERS; i++) {
        Worker *w = &workers[i];
        w->core = i;
        w->tex = texture(SIZE, SIZE);
        w->up = transfer(SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, BYTES);
        w->down = transfer(SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, BYTES);
        if (i == 2) {
            w->big = texture(BIG_W, BIG_H);
            w->big_up = transfer(SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, BIG_W * BIG_H * 4);
            w->big_down = transfer(SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, BIG_W * BIG_H * 4);
        }
    }
    int round = 0;
    bool released = false;
    Uint64 next = SDL_GetTicks() + 5000, begin = SDL_GetTicks(), frame = begin;
    for (;;) {
        const ProcUIStatus status = ProcUIProcessMessages(TRUE);
        if (status == PROCUI_STATUS_EXITING) {
            break;
        }
        if (status == PROCUI_STATUS_RELEASE_FOREGROUND) {
            if (!released) {
                released = true;
                round++;
            }
            gx2d_diag("telling the console it can take the foreground");
            ProcUIDrawDoneRelease();
            continue;
        }
        if (status != PROCUI_STATUS_IN_FOREGROUND) {
            continue;
        }
        if (released) {
            released = false;
            note("--- back, round %d", round);
            report("back");
        } else if (round == 0 && SDL_GetTicks() > next) {
            next += 5000;
            report("foreground");
        }
        /* any core (uploads, downloads, new textures, uploads to them), core 1, core 0, core 2, the big texture */
        const int due = (int)((SDL_GetTicks() - begin) / STAGE_MS);
        if (SDL_GetAtomicInt(&stage) < SDL_min(due, LAST_STAGE)) {
            const int n = SDL_AddAtomicInt(&stage, 1) + 1;
            note("stage %d", n);
            if (n == 1) {
                any = SDL_CreateThread(worker, "stress", &workers[ANY]);
            } else if (n >= 5 && n <= 7) {
                /* the affinity goes in the creation: set later, by the thread itself, the console ignored it */
                const int core = n == 5 ? 1 : n == 6 ? 0 : 2;
                running[core] = OSCreateThread(&fixed[core], fixed_worker, 0, (char *)&workers[core], stacks[core] + sizeof(stacks[core]),
                                               sizeof(stacks[core]), OSGetThreadPriority(main_thread),
                                               OS_THREAD_ATTRIB_AFFINITY_CPU0 << core);
                if (running[core]) {
                    OSSetThreadRunQuantum(&fixed[core], 1000);
                    OSResumeThread(&fixed[core]);
                } else {
                    fail("no thread", core, 0, 0);
                }
            } else if (n == 8) {
                SDL_SetAtomicInt(&use_big, 1);
            }
        }
#ifdef FAKE_HOME   /* for the emulator, with the instrumented driver: 3 seconds without the GPU, every 6 seconds */
        extern void gx2d_diag_foreground(bool on);
        static Uint64 fake;
        if (SDL_GetAtomicInt(&stage) == LAST_STAGE && SDL_GetTicks() > fake) {
            if (fake) {
                gx2d_diag_foreground(false);
                SDL_Delay(3000);
                gx2d_diag_foreground(true);
            }
            fake = SDL_GetTicks() + 6000;
        }
#endif
        const int ms = (int)(SDL_GetTicks() - frame);
        frame = SDL_GetTicks();
        if (ms > SDL_GetAtomicInt(&slowest)) {
            SDL_SetAtomicInt(&slowest, ms);
        }
        SDL_AddAtomicInt(&frames, 1);
        SDL_PumpEvents();
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(dev);
        SDL_GPUTexture *swap = NULL;
        const bool bad = SDL_GetAtomicInt(&failures) != 0 && SDL_GetAtomicInt(&stage) == LAST_STAGE;
        if (cb && SDL_WaitAndAcquireGPUSwapchainTexture(cb, win, &swap, NULL, NULL) && swap) {
            const bool all = SDL_GetAtomicInt(&stage) == LAST_STAGE;
            clear(cb, swap, bad ? 0.8f : round || all ? 0.0f : 0.4f, bad ? 0.0f : round ? 0.7f : all ? 0.0f : 0.4f,
                  bad || round ? 0.0f : all ? 0.7f : 0.4f);
        }
        if (cb) {
            SDL_SubmitGPUCommandBuffer(cb);
        }
    }

    note("exiting after round %d", round);
    SDL_SetAtomicInt(&stop, 1);
    for (int i = 0; i < WORKERS; i++) {
        if (i == ANY) {
            SDL_WaitThread(any, NULL);
        } else if (running[i]) {
            OSJoinThread(&fixed[i], NULL);
        }
    }
    OSJoinThread(&watch_thread, NULL);
    close(trace_fd);
    report("end");
    ProcUIShutdown();
    for (int i = 0; i < WORKERS; i++) {
        if (workers[i].fence) {
            SDL_ReleaseGPUFence(dev, workers[i].fence);
        }
    }
    SDL_DestroyGPUDevice(dev);
    note("device destroyed");
    SDL_Quit();
    note("done, %d failures", SDL_GetAtomicInt(&failures));
    return 0;
}
