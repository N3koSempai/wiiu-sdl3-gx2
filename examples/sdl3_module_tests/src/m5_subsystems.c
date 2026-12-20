/* m5 / s5: what does a game need besides graphics?
 *   m5 = linked against the import library (SDL3 module);  s5 = same source with SDL linked statically (control).
 * If something fails only in m5 it is a module bug; if it fails in both it is a limitation of the Wii U port of SDL.
 *
 * Automatic checks: threads, mutex, semaphore, atomics, timing, file I/O on the SD card, audio device (a tone is queued and
 * we check that the device consumes it). Interactive checks (tick themselves when you do them): gamepad buttons, axes and
 * d-pad, touch screen, rumble, USB keyboard and mouse (optional). The screen shows everything; the result is also written to
 * sd:/sdl3_m5_report.txt and sd:/sdl3_trace.txt. The app ends by itself after the interactive checks are done, or after 4 minutes. */
#include <SDL3/SDL.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>

#ifndef TEST_NAME
#define TEST_NAME "M5"
#endif
#ifdef M5_NO_AUDIO
#define M5_AUDIO_FLAG 0
#else
#define M5_AUDIO_FLAG SDL_INIT_AUDIO
#endif
#define SD_ROOT     "fs:/vol/external01/"
#define TRACE_FILE  SD_ROOT "sdl3_trace.txt"
#define REPORT_FILE SD_ROOT "sdl3_m5_report.txt"

void sdl3_import_trace(const char *msg)
{
    FILE *f = fopen(TRACE_FILE, "a");
    if (f) { fprintf(f, "[%s] %s\n", TEST_NAME, msg); fclose(f); }
}

static SDL_ThreadID g_main_tid;
static void SDLCALL log_to_trace(void *userdata, int category, SDL_LogPriority priority, const char *message)
{
    (void)userdata; (void)category; (void)priority;
    if (SDL_GetCurrentThreadID() == g_main_tid) {   /* other threads: no file I/O from inside a log call */
        char line[260];
        snprintf(line, sizeof line, "sdl log: %s", message);
        sdl3_import_trace(line);
    }
}

/* ---------------------------------------------------------------------------------------------------------------- items */
enum { PEND, OK, FAIL, INFO };
enum {
    I_INFO, I_THREAD, I_MUTEX, I_SEM, I_TIME, I_FILE_RW, I_FILE_DIR, I_FILE_REL, I_AUDIO_OPEN, I_AUDIO_RUN,
    I_JOY_FOUND, I_BTN, I_AXIS, I_HAT, I_RUMBLE, I_TOUCH, I_KEYBOARD, I_MOUSE,
    I_COUNT
};
static const char *const k_names[I_COUNT] = {
    "system", "threads", "mutex+atomic", "semaphore", "timing", "file write/read", "directory + paths", "relative path",
    "audio open", "audio consumed", "gamepad found", "gamepad button", "gamepad axis", "gamepad d-pad", "rumble",
    "touch screen", "USB keyboard", "USB mouse"
};
/* The interactive ones (from I_BTN on) must be done by the person; keyboard and mouse are optional. */
static struct { int state; char note[100]; } g_item[I_COUNT];

static void item(int i, int state, const char *fmt, ...)
{
    va_list ap;
    char line[200];
    if (g_item[i].state == OK && state != OK) { return; }   /* never downgrade an OK */
    g_item[i].state = state;
    va_start(ap, fmt);
    vsnprintf(g_item[i].note, sizeof g_item[i].note, fmt, ap);
    va_end(ap);
    snprintf(line, sizeof line, "%s %s: %s", state == OK ? "OK  " : state == FAIL ? "FAIL" : state == INFO ? "info" : "....",
             k_names[i], g_item[i].note);
    sdl3_import_trace(line);
}

/* ---------------------------------------------------------------------------------------------------------------- threads */
static SDL_Mutex *g_mutex;
static SDL_AtomicInt g_atomic;
static SDL_Semaphore *g_sem;
static int g_counter;

static int thread_fn(void *data)
{
    for (int i = 0; i < 2000; i++) {
        SDL_LockMutex(g_mutex);
        g_counter++;
        SDL_UnlockMutex(g_mutex);
        SDL_AddAtomicInt(&g_atomic, 1);
    }
    if (data) { SDL_SignalSemaphore((SDL_Semaphore *)data); }
    return 42;
}

static void test_threads(void)
{
    SDL_Thread *t[3];
    int status[3] = { 0, 0, 0 }, created = 0, good = 0;
    g_mutex = SDL_CreateMutex();
    g_sem = SDL_CreateSemaphore(0);
    SDL_SetAtomicInt(&g_atomic, 0);
    g_counter = 0;
    if (!g_mutex || !g_sem) { item(I_MUTEX, FAIL, "could not create mutex/semaphore: %s", SDL_GetError()); return; }

    for (int i = 0; i < 3; i++) {
        t[i] = SDL_CreateThread(thread_fn, "m5 worker", i == 0 ? g_sem : NULL);
        if (t[i]) { created++; }
    }
    for (int i = 0; i < 3; i++) {
        if (t[i]) { SDL_WaitThread(t[i], &status[i]); if (status[i] == 42) { good++; } }
    }
    if (created < 3) { item(I_THREAD, FAIL, "only %d/3 threads created: %s", created, SDL_GetError()); }
    else if (good < 3) { item(I_THREAD, FAIL, "3 threads created, only %d returned the right status", good); }
    else { item(I_THREAD, OK, "3 threads created, joined and returned 42"); }

    if (g_counter == 6000 && SDL_GetAtomicInt(&g_atomic) == 6000) { item(I_MUTEX, OK, "3 threads x 2000: counter=%d atomic=%d", g_counter, SDL_GetAtomicInt(&g_atomic)); }
    else { item(I_MUTEX, FAIL, "counter=%d atomic=%d (expected 6000)", g_counter, SDL_GetAtomicInt(&g_atomic)); }

    if (SDL_WaitSemaphoreTimeout(g_sem, 1000)) { item(I_SEM, OK, "signalled by another thread"); }
    else { item(I_SEM, FAIL, "never signalled"); }
}

/* ---------------------------------------------------------------------------------------------------------------- timing */
static void test_timing(void)
{
    const Uint64 t0 = SDL_GetTicks(), p0 = SDL_GetPerformanceCounter();
    SDL_Delay(100);
    const Uint64 dt = SDL_GetTicks() - t0;
    const double pd = (double)(SDL_GetPerformanceCounter() - p0) / (double)SDL_GetPerformanceFrequency() * 1000.0;
    if (dt >= 95 && dt <= 200 && pd >= 95.0 && pd <= 200.0) { item(I_TIME, OK, "Delay(100): %llu ms, perf counter %.1f ms", (unsigned long long)dt, pd); }
    else { item(I_TIME, FAIL, "Delay(100): %llu ms, perf counter %.1f ms", (unsigned long long)dt, pd); }
}

/* ---------------------------------------------------------------------------------------------------------------- files */
static SDL_EnumerationResult SDLCALL count_entries(void *userdata, const char *dirname, const char *fname)
{
    (void)dirname; (void)fname;
    (*(int *)userdata)++;
    return SDL_ENUM_CONTINUE;
}

static void test_files(void)
{
    enum { N = 64 * 1024 };
    static Uint8 buf[N];
    const char *path = SD_ROOT "sdl3_m5_test.bin";
    SDL_PathInfo info;
    size_t got = 0;
    int entries = 0;

    for (int i = 0; i < N; i++) { buf[i] = (Uint8)((i * 7 + (i >> 8)) & 0xFF); }
    SDL_IOStream *io = SDL_IOFromFile(path, "wb");
    if (!io) { item(I_FILE_RW, FAIL, "cannot open for writing: %s", SDL_GetError()); }
    else {
        const size_t w = SDL_WriteIO(io, buf, N);
        SDL_CloseIO(io);
        void *back = SDL_LoadFile(path, &got);
        if (w != N) { item(I_FILE_RW, FAIL, "wrote %zu of %d bytes: %s", w, N, SDL_GetError()); }
        else if (!back || got != N) { item(I_FILE_RW, FAIL, "read back %zu bytes: %s", got, SDL_GetError()); }
        else if (memcmp(back, buf, N) != 0) { item(I_FILE_RW, FAIL, "data read back differs"); }
        else { item(I_FILE_RW, OK, "wrote and read back %d bytes", N); }
        SDL_free(back);
    }

    /* seek + partial read */
    io = SDL_IOFromFile(path, "rb");
    if (io) {
        Uint8 b = 0;
        const Sint64 pos = SDL_SeekIO(io, 12345, SDL_IO_SEEK_SET);
        SDL_ReadIO(io, &b, 1);
        SDL_CloseIO(io);
        if (pos != 12345 || b != buf[12345]) { item(I_FILE_RW, FAIL, "seek/read mismatch (pos=%lld)", (long long)pos); }
    }

    const bool info_ok = SDL_GetPathInfo(path, &info);
    const bool dir_ok = SDL_EnumerateDirectory(SD_ROOT, count_entries, &entries);
    const char *base = SDL_GetBasePath();
    const bool removed = SDL_RemovePath(path);
    const bool gone = !SDL_GetPathInfo(path, &info);
    if (info_ok && dir_ok && entries > 0 && removed && gone) {
        item(I_FILE_DIR, OK, "info, %d root entries, remove ok; base path=%s", entries, base ? base : "(null)");
    } else {
        item(I_FILE_DIR, FAIL, "info=%d dir=%d(%d entries) remove=%d gone=%d: %s", info_ok, dir_ok, entries, removed, gone, SDL_GetError());
    }

    /* A path without a device: what does a game that opens "save.dat" get? */
    io = SDL_IOFromFile("sdl3_m5_rel.txt", "wb");
    if (io) { SDL_WriteIO(io, "x", 1); SDL_CloseIO(io); SDL_RemovePath("sdl3_m5_rel.txt"); item(I_FILE_REL, OK, "relative paths work"); }
    else { item(I_FILE_REL, INFO, "relative paths do NOT work (use fs:/vol/external01/...): %s", SDL_GetError()); }
}

/* ---------------------------------------------------------------------------------------------------------------- audio */
static SDL_AudioStream *g_audio;
static double g_phase;

static void queue_tone(double hz, double seconds)
{
    enum { RATE = 48000 };
    const int frames = (int)(RATE * seconds);
    static Sint16 pcm[RATE * 2 * 2];   /* up to 2 s, stereo */
    if (frames > RATE * 2) { return; }
    for (int i = 0; i < frames; i++) {
        const double env = i < 500 ? i / 500.0 : (frames - i < 500 ? (frames - i) / 500.0 : 1.0);
        const Sint16 s = (Sint16)(sin(g_phase) * 7000.0 * env);
        g_phase += 2.0 * 3.14159265358979 * hz / RATE;
        pcm[i * 2] = s; pcm[i * 2 + 1] = s;
    }
    SDL_PutAudioStreamData(g_audio, pcm, frames * 4);
}

static void test_audio_open(void)
{
#ifdef M5_NO_AUDIO
    item(I_AUDIO_OPEN, INFO, "skipped in this build (M5_NO_AUDIO)");
    item(I_AUDIO_RUN, INFO, "skipped in this build (M5_NO_AUDIO)");
    return;
#else
    /* Every step is traced BEFORE it runs: if the console hangs, the last line says which call did it. */
    int count = 0;
    sdl3_import_trace("audio: SDL_GetAudioPlaybackDevices");
    SDL_AudioDeviceID *devs = SDL_GetAudioPlaybackDevices(&count);
    const SDL_AudioSpec spec = { SDL_AUDIO_S16, 2, 48000 };
    SDL_free(devs);
    sdl3_import_trace("audio: SDL_OpenAudioDeviceStream");
    g_audio = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
    if (!g_audio) { item(I_AUDIO_OPEN, FAIL, "%d playback devices; cannot open: %s", count, SDL_GetError()); return; }
    sdl3_import_trace("audio: opened; SDL_GetAudioStreamDevice");
    const SDL_AudioDeviceID dev = SDL_GetAudioStreamDevice(g_audio);
    sdl3_import_trace("audio: SDL_GetAudioDeviceName");
    const char *name = SDL_GetAudioDeviceName(dev);
    sdl3_import_trace("audio: SDL_GetCurrentAudioDriver");
    const char *drv = SDL_GetCurrentAudioDriver();
    item(I_AUDIO_OPEN, OK, "driver=%s device=%s (%d devices)", drv ? drv : "?", name ? name : "?", count);
    sdl3_import_trace("audio: SDL_ResumeAudioStreamDevice");
    SDL_ResumeAudioStreamDevice(g_audio);
    sdl3_import_trace("audio: resumed; queueing the first tone");
    queue_tone(440.0, 0.6);
    sdl3_import_trace("audio: first tone queued");
#endif
}

/* ---------------------------------------------------------------------------------------------------------------- main */
static void open_all_joysticks(SDL_Joystick **opened, int *n_opened, int max)
{
    int count = 0;
    SDL_JoystickID *ids = SDL_GetJoysticks(&count);
    for (int i = 0; i < count; i++) {
        bool already = false;
        for (int k = 0; k < *n_opened; k++) { if (SDL_GetJoystickID(opened[k]) == ids[i]) { already = true; } }
        if (!already && *n_opened < max) {
            SDL_Joystick *j = SDL_OpenJoystick(ids[i]);
            if (j) {
                opened[(*n_opened)++] = j;
                item(I_JOY_FOUND, OK, "%s: %d buttons, %d axes, %d hats%s", SDL_GetJoystickName(j), SDL_GetNumJoystickButtons(j),
                     SDL_GetNumJoystickAxes(j), SDL_GetNumJoystickHats(j), SDL_IsGamepad(ids[i]) ? " (gamepad mapping)" : " (no gamepad mapping)");
            }
        }
    }
    SDL_free(ids);
}

static void draw(SDL_Renderer *r, const char *live, int secs_left)
{
    static const SDL_Color col[4] = { {255, 220, 60, 255}, {80, 255, 80, 255}, {255, 80, 80, 255}, {200, 200, 200, 255} };
    static const char *const tag[4] = { "....", "OK  ", "FAIL", "info" };
    char line[200];
    float y = 4.0f;
    SDL_SetRenderDrawColor(r, 0, 0, 0, 255);
    SDL_RenderClear(r);
    SDL_SetRenderScale(r, 2.0f, 2.0f);
    SDL_SetRenderDrawColor(r, 120, 200, 255, 255);
    SDL_RenderDebugText(r, 4.0f, y, TEST_NAME ": what does a game need besides graphics?  (HOME to quit)");
    y += 12.0f;
    for (int i = 0; i < I_COUNT; i++) {
        const int st = g_item[i].state;
        SDL_SetRenderDrawColor(r, col[st].r, col[st].g, col[st].b, 255);
        snprintf(line, sizeof line, "[%s] %s: %s", tag[st], k_names[i], st == PEND ? (i >= I_JOY_FOUND ? "do it now" : "...") : g_item[i].note);
        line[79] = 0;
        SDL_RenderDebugText(r, 4.0f, y, line);
        y += 9.0f;
    }
    y += 4.0f;
    SDL_SetRenderDrawColor(r, 255, 255, 255, 255);
    SDL_RenderDebugText(r, 4.0f, y, live);
    snprintf(line, sizeof line, "time left: %d s", secs_left);
    SDL_RenderDebugText(r, 4.0f, y + 10.0f, line);
    SDL_SetRenderScale(r, 1.0f, 1.0f);
    SDL_RenderPresent(r);
}

static void write_report(void)
{
    FILE *f = fopen(REPORT_FILE, "a");
    if (!f) { return; }
    fprintf(f, "== %s ==\n", TEST_NAME);
    for (int i = 0; i < I_COUNT; i++) {
        fprintf(f, "%-4s %-18s %s\n", g_item[i].state == OK ? "OK" : g_item[i].state == FAIL ? "FAIL" : g_item[i].state == INFO ? "info" : "--",
                k_names[i], g_item[i].note);
    }
    fclose(f);
}

int main(void)
{
    SDL_Joystick *joys[8];
    int n_joys = 0;
    char live[160] = "last event: (none yet)";
    bool tone_checked = false;

    sdl3_import_trace("main: start");
    g_main_tid = SDL_GetCurrentThreadID();
    if (!SDL_Init(SDL_INIT_VIDEO | M5_AUDIO_FLAG | SDL_INIT_JOYSTICK | SDL_INIT_GAMEPAD | SDL_INIT_EVENTS)) {
        sdl3_import_trace(SDL_GetError());
        item(I_INFO, FAIL, "SDL_Init failed: %s", SDL_GetError());
    }
    /* The GamePad touch panel only reaches a window that is SHOWN on the GamePad (see video/wiiu/SDL_wiiuinput.c), and the default
     * is the TV only. "both" shows the same window on the TV and the GamePad. The hint's name is defined in an internal header of the
     * Wii U port (not in SDL3/SDL_hints.h), so it is written out here. Values: tv, gamepad, both. */
    SDL_SetHint("SDL_WIIU_WINDOW_TARGET", "both");
    SDL_SetLogOutputFunction(log_to_trace, NULL);
    SDL_SetLogPriorities(SDL_LOG_PRIORITY_INFO);
    SDL_Window *win = SDL_CreateWindow(TEST_NAME, 1280, 720, 0);
    SDL_Renderer *ren = win ? SDL_CreateRenderer(win, NULL) : NULL;
    if (!ren) { sdl3_import_trace("no renderer"); return 1; }

    { int nd = 0; SDL_DisplayID *d = SDL_GetDisplays(&nd); SDL_free(d);
      item(I_INFO, INFO, "SDL %d.%d.%d, %d displays, video=%s, %d cores, %d MiB RAM", SDL_MAJOR_VERSION, SDL_MINOR_VERSION, SDL_MICRO_VERSION, nd,
           SDL_GetCurrentVideoDriver(), SDL_GetNumLogicalCPUCores(), SDL_GetSystemRAM()); }

    test_threads();
    test_timing();
    test_files();
    test_audio_open();
    open_all_joysticks(joys, &n_joys, 8);
    if (n_joys == 0) { item(I_JOY_FOUND, FAIL, "no joystick reported by SDL"); }
    { int nt = 0; SDL_TouchID *td = SDL_GetTouchDevices(&nt); SDL_free(td); sdl3_import_trace(nt ? "touch device present" : "no touch device listed"); }

    const Uint64 start = SDL_GetTicks();
    Uint64 all_done_at = 0, last_beep = SDL_GetTicks();
    bool running = true, rumbled = false;
    while (running && SDL_GetTicks() - start < 240000) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            switch (e.type) {
            case SDL_EVENT_QUIT: running = false; break;
            case SDL_EVENT_JOYSTICK_ADDED: open_all_joysticks(joys, &n_joys, 8); break;
            case SDL_EVENT_JOYSTICK_BUTTON_DOWN:
                snprintf(live, sizeof live, "last event: button %d down (joystick %u)", (int)e.jbutton.button, (unsigned)e.jbutton.which);
                item(I_BTN, OK, "button %d seen", (int)e.jbutton.button);
                if (g_audio && SDL_GetAudioStreamQueued(g_audio) < 4000) { queue_tone(660.0 + 40.0 * e.jbutton.button, 0.12); }
                if (!rumbled && n_joys > 0) {
                    rumbled = true;
                    if (SDL_RumbleJoystick(joys[0], 0xFFFF, 0xFFFF, 300)) { item(I_RUMBLE, OK, "SDL_RumbleJoystick accepted (did the GamePad vibrate?)"); }
                    else { item(I_RUMBLE, INFO, "rumble not available: %s", SDL_GetError()); }
                }
                break;
            case SDL_EVENT_JOYSTICK_AXIS_MOTION:
                if (e.jaxis.value > 16000 || e.jaxis.value < -16000) {
                    snprintf(live, sizeof live, "last event: axis %d = %d", (int)e.jaxis.axis, (int)e.jaxis.value);
                    item(I_AXIS, OK, "axis %d moved to %d", (int)e.jaxis.axis, (int)e.jaxis.value);
                }
                break;
            case SDL_EVENT_JOYSTICK_HAT_MOTION:
                if (e.jhat.value != SDL_HAT_CENTERED) {
                    snprintf(live, sizeof live, "last event: d-pad hat %d value %d", (int)e.jhat.hat, (int)e.jhat.value);
                    item(I_HAT, OK, "hat %d value %d", (int)e.jhat.hat, (int)e.jhat.value);
                }
                break;
            case SDL_EVENT_FINGER_DOWN:
                snprintf(live, sizeof live, "last event: touch at %.2f, %.2f", e.tfinger.x, e.tfinger.y);
                item(I_TOUCH, OK, "touch at %.2f, %.2f", e.tfinger.x, e.tfinger.y);
                break;
            case SDL_EVENT_KEY_DOWN:
                snprintf(live, sizeof live, "last event: key %s", SDL_GetKeyName(e.key.key));
                item(I_KEYBOARD, OK, "key %s", SDL_GetKeyName(e.key.key));
                break;
            case SDL_EVENT_MOUSE_BUTTON_DOWN:
                if (e.button.which != SDL_TOUCH_MOUSEID) {
                    snprintf(live, sizeof live, "last event: mouse button %d", (int)e.button.button);
                    item(I_MOUSE, OK, "button %d", (int)e.button.button);
                }
                break;
            default: break;
            }
        }

        /* Audio: after the first tone has had time to play, the queue must have been consumed by the device. */
        if (g_audio && !tone_checked && SDL_GetTicks() - start > 1500) {
            tone_checked = true;
            const int left = SDL_GetAudioStreamQueued(g_audio);
            if (left == 0) { item(I_AUDIO_RUN, OK, "device consumed the tone (you should have heard a beep)"); }
            else { item(I_AUDIO_RUN, FAIL, "%d bytes still queued after 1.5 s: device is not consuming data", left); }
        }
        if (g_audio && SDL_GetTicks() - last_beep > 15000) { last_beep = SDL_GetTicks(); queue_tone(440.0, 0.3); }

        /* Finish 6 s after every mandatory interactive check is done (keyboard, mouse and rumble are optional). */
        const bool done = g_item[I_BTN].state == OK && g_item[I_AXIS].state == OK && g_item[I_HAT].state == OK && g_item[I_TOUCH].state == OK;
        if (done && !all_done_at) { all_done_at = SDL_GetTicks(); }
        if (all_done_at && SDL_GetTicks() - all_done_at > 6000) { running = false; }

        draw(ren, live, (int)((240000 - (SDL_GetTicks() - start)) / 1000));
        SDL_Delay(16);
    }

    write_report();
    for (int i = 0; i < n_joys; i++) { SDL_CloseJoystick(joys[i]); }
    if (g_audio) { SDL_DestroyAudioStream(g_audio); }
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    sdl3_import_trace("main: end");
    return 0;
}
