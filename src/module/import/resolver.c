/* Librería de importación del módulo SDL3: resuelve, una sola vez al arrancar la app, los símbolos del módulo `homebrew_sdl3`.
 * Cada función SDL_* de la app es un stub (generado por tools/gen-sdl3-import.sh) que salta a un puntero de una tabla;
 * este código rellena esa tabla con OSDynLoad. Si el módulo no está instalado, muestra un mensaje claro y se detiene. */
#include <coreinit/dynload.h>
#include <coreinit/debug.h>
#include <coreinit/memdefaultheap.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

/* Traza opcional en la SD: la app la activa definiendo (en su código) sdl3_import_trace; si no, no hace nada. */
__attribute__((weak)) void sdl3_import_trace(const char *msg);
#define TRACE(m) do { if (sdl3_import_trace) sdl3_import_trace(m); } while (0)

typedef struct { const char *name; void **ptr; void *anchor; } sdl3_import_entry;
extern const sdl3_import_entry __start_sdl3_imports[], __stop_sdl3_imports[];

#define SDL3_MODULE_NAME "homebrew_sdl3"
#define SDL3_ABI_EXPECTED 1

/* El stub de un símbolo ausente llega aquí con r3 = nombre. */
void sdl3_import_missing(const char *name) {
    char msg[300];
    snprintf(msg, sizeof(msg),
             "SDL3: this app uses %s, but the installed module does not provide it.\n"
             "Install the current version of sdl3.wms in\n"
             "sd:/wiiu/environments/aroma/modules/ and restart Aroma.", name);
    OSFatal(msg);
    for (;;) {}
}

/* The module uses AX (sndcore2) for audio, but WUMSLoader only brings that library in late, for the module, and AX then hangs inside
 * AXInitWithParams (found with the DIAG module: docs/MODULE_INTERNALS.md, lesson 2). If the APP imports sndcore2 itself, as an app with a
 * statically linked SDL does, it loads normally and audio works. Referencing one AX function here makes the linker add the import
 * to every app that uses this library, so a developer does not need to know. */
#include <sndcore2/core.h>
void *volatile sdl3_import_keep_sndcore2 = (void *)AXInit;

char sdl3_import_anchor;   /* referenciado por todos los stubs: obliga a enlazar este objeto y lazy.S */

static int sdl3_import_done;
static OSDynLoad_Module sdl3_import_mod;

/* Al terminar la app: SDL registró sus atexit dentro del módulo (cierre de ProcUI...), que nunca saldría solo. */
static void sdl3_import_atexit(void) {
    int (*run)(void) = NULL;
    if (sdl3_import_mod && OSDynLoad_FindExport(sdl3_import_mod, OS_DYNLOAD_EXPORT_FUNC, "homebrew_sdl3_run_atexit", (void **) &run) == OS_DYNLOAD_OK && run) {
        TRACE("atexit: running the module atexit handlers");
        run();
        TRACE("atexit: done");
    }
}

/* Se llama la primera vez que la app usa cualquier función SDL_* (ver lazy.S): no dependemos de constructores estáticos. */
void sdl3_import_resolve_all(void) {
    if (sdl3_import_done) return;
    sdl3_import_done = 1;
    OSDynLoad_Module mod = NULL;
    TRACE("resolver: OSDynLoad_Acquire(homebrew_sdl3)");
    OSDynLoad_Error err = OSDynLoad_Acquire(SDL3_MODULE_NAME, &mod);
    if (err != OS_DYNLOAD_OK || mod == NULL) {
        char msg[400];
        snprintf(msg, sizeof(msg),
                 "This app needs the SDL3 module (sdl3.wms), which is not loaded (error %08X).\n\n"
                 "Copy sdl3.wms to\nsd:/wiiu/environments/aroma/modules/\nand restart the console with Aroma.",
                 (unsigned) err);
        OSFatal(msg);
        for (;;) {}
    }
    TRACE("resolver: module found");
    int (*abi)(void) = NULL;
    if (OSDynLoad_FindExport(mod, OS_DYNLOAD_EXPORT_FUNC, "homebrew_sdl3_abi_version", (void **) &abi) != OS_DYNLOAD_OK || !abi
        || abi() != SDL3_ABI_EXPECTED) {
        OSFatal("The installed SDL3 module is not compatible with this app (different ABI version).\n"
                "Update sdl3.wms in sd:/wiiu/environments/aroma/modules/ and restart Aroma.");
        for (;;) {}
    }
    TRACE("resolver: ABI matches, resolving table");
    for (const sdl3_import_entry *e = __start_sdl3_imports; e < __stop_sdl3_imports; ++e) {
        void *fn = NULL;
        if (OSDynLoad_FindExport(mod, OS_DYNLOAD_EXPORT_FUNC, e->name, &fn) == OS_DYNLOAD_OK && fn) *e->ptr = fn;
        /* si no existe, el puntero sigue en el stub de arranque: fallará (con mensaje) solo si la app la llama */
    }
    sdl3_import_mod = mod;
    /* Heap de la app para SDL y el driver (ver src/module/main.c): le pasamos las funciones que ESTA app tiene importadas. */
    {
        int (*set_heap)(void *(*)(uint32_t, int32_t), void (*)(void *)) = NULL;
        if (OSDynLoad_FindExport(mod, OS_DYNLOAD_EXPORT_FUNC, "homebrew_sdl3_set_heap", (void **) &set_heap) == OS_DYNLOAD_OK && set_heap) {
            TRACE("resolver: passing the app heap to the module");
            int r = set_heap((void *(*)(uint32_t, int32_t)) MEMAllocFromDefaultHeapEx, (void (*)(void *)) MEMFreeToDefaultHeap);
            TRACE(r == 0 ? "resolver: app heap installed" : "resolver: ERROR installing the app heap");
        }
    }
    atexit(sdl3_import_atexit);
    TRACE("resolver: table resolved");
}
