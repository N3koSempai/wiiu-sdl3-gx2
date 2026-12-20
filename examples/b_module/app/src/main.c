/* b_module: prueba H6 (módulo Aroma). Intenta cargar los módulos probeN (N exports) y la ausencia de uno inexistente.
 * Para cada módulo: OSDynLoad_Acquire, lee el dato exportado, resuelve las N funciones con OSDynLoad_FindExport,
 * las llama y comprueba el resultado, y mide el tiempo de resolución. */
#include <coreinit/dynload.h>
#include <coreinit/time.h>
#include <whb/log.h>
#include <whb/log_console.h>
#include <whb/proc.h>
#include <stdio.h>

typedef int (*fn_t)(int);

static void test_module(int n)
{
    char name[48];
    snprintf(name, sizeof(name), "homebrew_probe%d", n);
    OSDynLoad_Module mod = NULL;
    OSDynLoad_Error e = OSDynLoad_Acquire(name, &mod);
    if (e != OS_DYNLOAD_OK) {
        WHBLogPrintf("%-18s NO CARGADO (Acquire err=0x%08X)", name, (unsigned)e);
        return;
    }
    int *data = NULL;
    e = OSDynLoad_FindExport(mod, TRUE, "probe_data_value", (void **)&data);
    int dv = (e == OS_DYNLOAD_OK && data) ? *data : -1;

    int ok = 0, bad_find = 0, bad_val = 0, first_bad = -1;
    OSTime t0 = OSGetSystemTime();
    for (int i = 0; i < n; i++) {
        char fn[32];
        snprintf(fn, sizeof(fn), "probe_fn_%d", i);
        fn_t f = NULL;
        if (OSDynLoad_FindExport(mod, FALSE, fn, (void **)&f) != OS_DYNLOAD_OK || !f) {
            if (first_bad < 0) first_bad = i;
            bad_find++;
            continue;
        }
        if (f(1000) != 1000 + i) {
            if (first_bad < 0) first_bad = i;
            bad_val++;
            continue;
        }
        ok++;
    }
    OSTime dt = OSTicksToMicroseconds(OSGetSystemTime() - t0);
    WHBLogPrintf("%-18s OK dato=%d  funciones ok=%d/%d  noenc=%d  valmal=%d  1a_mala=%d  t=%lld us", name, dv, ok, n,
                 bad_find, bad_val, first_bad, (long long)dt);
    OSDynLoad_Release(mod);
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    WHBProcInit();
    WHBLogConsoleInit();
    #ifdef B_ONLY_MISSING
    WHBLogPrintf("B2: MODULO AUSENTE (H6)");
#else
    WHBLogPrintf("B: PRUEBA DE MODULO AROMA (H6)");
#endif
    WHBLogPrintf("Modulos esperados en sd:/wiiu/environments/aroma/modules/");
    WHBLogPrintf("");

#ifdef B_ONLY_MISSING
    /* App aparte: si pedir un módulo inexistente bloquea la consola, no arrastra a la prueba principal. */
    WHBLogPrintf("Pidiendo un modulo que NO existe...");
    WHBLogConsoleDraw();
    OSDynLoad_Module m = NULL;
    OSDynLoad_Error e = OSDynLoad_Acquire("homebrew_noexiste_zzz", &m);
    WHBLogPrintf("%-18s Acquire err=0x%08X (esperado: error, sin cuelgue)", "homebrew_noexiste", (unsigned)e);
#else
    static const int ns[] = {500, 1500, 3000, 6000};
    for (unsigned i = 0; i < sizeof(ns) / sizeof(ns[0]); i++) {
        test_module(ns[i]);
    }
#endif
    WHBLogPrintf("");
    WHBLogPrintf("Fin. Salir con HOME.");

    while (WHBProcIsRunning()) {
        WHBLogConsoleDraw();
        OSSleepTicks(OSMillisecondsToTicks(50));
    }
    WHBLogConsoleFree();
    WHBProcShutdown();
    return 0;
}
