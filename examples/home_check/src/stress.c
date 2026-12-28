/* GPU calls from three threads, one per core, that never stop while the HOME menu is opened and closed. Each thread uploads a
 * new value to its texture, now and then downloads it in the same command buffer, and checks that it gets that value back:
 * a call that is lost, runs out of order or reaches GX2 at the wrong time shows up as a wrong value, a fence that never
 * signals or a hang. The core 2 thread also updates a 1280x720 texture, like a video: without merging, a few seconds in the
 * HOME menu would take all the memory.
 *
 * The screen is GRAY until the first return, then GREEN (no failures) or RED. Open HOME and go back five times, some of them
 * quickly and one after ten seconds or more, then close the application from the HOME menu.
 * Results go to sd:/home_stress.txt. */
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <coreinit/foreground.h>
#include <coreinit/thread.h>
#include <proc_ui/procui.h>
#include <malloc.h>
#include <stdio.h>

#define LOG_FILE "fs:/vol/external01/home_stress.txt"
#define SIZE   64
#define BYTES  (SIZE * SIZE * 4)
#define BIG_W  1280
#define BIG_H  720

typedef struct
{
    int core;
    SDL_GPUTexture *tex, *big;
    SDL_GPUTransferBuffer *up, *down, *big_up, *big_down;
    SDL_GPUFence *fence;
    Uint32 expected, value;
    SDL_AtomicInt uploads, checked, away_uploads;
} Worker;

static SDL_GPUDevice *dev;
static SDL_AtomicInt failures, away, stop;
static Worker workers[3];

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
    if (SDL_AddAtomicInt(&failures, 1) < 20) {
        note("FAIL core %d: %s (got %08x, expected %08x) %s", core, what, (unsigned)got, (unsigned)expected, SDL_GetError());
    }
}

static void SDLCALL to_file(void *u, int category, SDL_LogPriority priority, const char *msg)
{
    static SDL_AtomicInt lines;
    (void)u;
    (void)category;
    if (priority >= SDL_LOG_PRIORITY_WARN && SDL_AddAtomicInt(&lines, 1) < 40) {
        note("log: %s", msg);
    }
}

static void save_callback(void)
{
    OSSavesDone_ReadyToRelease();
}

static uint32_t release_callback(void *context)
{
    (void)context;
    SDL_SetAtomicInt(&away, 1);
    return 0;
}

static uint32_t acquire_callback(void *context)
{
    (void)context;
    SDL_SetAtomicInt(&away, 0);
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
        if (w->big) {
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
    OSSetThreadAffinity(OSGetCurrentThread(), OS_THREAD_ATTRIB_AFFINITY_CPU0 << w->core);
    SDL_Delay(1);
    while (!SDL_GetAtomicInt(&stop)) {
        collect(w);
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(dev);
        if (!cb) {
            fail("no command buffer", w->core, 0, 0);
            SDL_Delay(100);
            continue;
        }
        const Uint32 value = ((Uint32)(w->core + 1) << 24) | (++w->value & 0xFFFFFF);
        SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
        upload(cp, w->up, w->tex, SIZE, SIZE, value);
        if (w->big) {
            upload(cp, w->big_up, w->big, BIG_W, BIG_H, value);
        }
        const bool check = !w->fence && w->value % 4 == 0;
        if (check) {
            download(cp, w->tex, SIZE, SIZE, w->down);
            if (w->big) {
                download(cp, w->big, BIG_W, BIG_H, w->big_down);
            }
        }
        /* a texture that is released with its work queued */
        SDL_GPUTexture *t = texture(SIZE, SIZE);
        if (t) {
            upload(cp, w->up, t, SIZE, SIZE, value);
            SDL_ReleaseGPUTexture(dev, t);
        } else {
            fail("no texture", w->core, 0, 0);
        }
        SDL_EndGPUCopyPass(cp);
        if (check) {
            w->expected = value;
            w->fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cb);
        } else {
            SDL_SubmitGPUCommandBuffer(cb);
        }
        SDL_AddAtomicInt(&w->uploads, 1);
        if (SDL_GetAtomicInt(&away)) {
            SDL_AddAtomicInt(&w->away_uploads, 1);
        }
        SDL_DelayNS(w->big ? 2000000 : 500000);
    }
    return 0;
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
    for (int i = 0; i < 3; i++) {
        Worker *w = &workers[i];
        note("%s: core %d: %d uploads (%d in the background), %d checked", when, w->core, SDL_GetAtomicInt(&w->uploads),
             SDL_GetAtomicInt(&w->away_uploads), SDL_GetAtomicInt(&w->checked));
    }
    note("%s: %d failures, %u KB in use", when, SDL_GetAtomicInt(&failures), (unsigned)(mallinfo().uordblks / 1024));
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

    SDL_Thread *threads[3];
    for (int i = 0; i < 3; i++) {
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
    for (int i = 0; i < 3; i++) {
        threads[i] = SDL_CreateThread(worker, "stress", &workers[i]);
    }

    int round = 0;
    bool released = false;
    Uint64 next = SDL_GetTicks() + 5000;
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
        SDL_PumpEvents();
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(dev);
        SDL_GPUTexture *swap = NULL;
        const bool bad = SDL_GetAtomicInt(&failures) != 0;
        if (cb && SDL_WaitAndAcquireGPUSwapchainTexture(cb, win, &swap, NULL, NULL) && swap) {
            clear(cb, swap, bad ? 0.8f : round ? 0.0f : 0.4f, bad ? 0.0f : round ? 0.7f : 0.4f, bad || round ? 0.0f : 0.4f);
        }
        if (cb) {
            SDL_SubmitGPUCommandBuffer(cb);
        }
    }

    note("exiting after round %d", round);
    SDL_SetAtomicInt(&stop, 1);
    for (int i = 0; i < 3; i++) {
        SDL_WaitThread(threads[i], NULL);
    }
    report("end");
    ProcUIShutdown();
    for (int i = 0; i < 3; i++) {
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
