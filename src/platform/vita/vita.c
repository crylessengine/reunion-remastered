#include "platform/vita/vita.h"

#include <SDL3/SDL.h>

#ifdef SDL_PLATFORM_VITA
#include <psp2/power.h>

// Read by the C library and the system before main. The defaults (32 MB and
// 256 KB) are small for an import and for the game's deeper calls.
unsigned int _newlib_heap_size_user = 160 * 1024 * 1024;
unsigned int sceUserMainThreadStackSize = 4 * 1024 * 1024;

static SDL_IOStream *log_file;
static SDL_LogOutputFunction log_before;

static void SDLCALL log_line(void *data, int category, SDL_LogPriority priority, const char *text)
{
    SDL_IOprintf(log_file, "%s\n", text);
    SDL_FlushIO(log_file);  // a crash loses nothing
    if (log_before)
        log_before(data, category, priority, text);
}

void vita_init(void)
{
    scePowerSetArmClockFrequency(444);
    scePowerSetBusClockFrequency(222);
    scePowerSetGpuClockFrequency(222);
    scePowerSetGpuXbarClockFrequency(166);
    SDL_CreateDirectory("ux0:data/reunion");
    log_file = SDL_IOFromFile(VITA_DIR "log.txt", "w");
    if (log_file) {
        void *data;
        SDL_GetLogOutputFunction(&log_before, &data);
        SDL_SetLogOutputFunction(log_line, data);
    }
}

char *vita_find_archive(void)
{
    static const char *const kinds[] = {"*.zip", "*.iso"};
    char *found = nullptr;
    for (int i = 0; !found && i < (int)SDL_arraysize(kinds); i++) {
        int n = 0;
        char **names = SDL_GlobDirectory(VITA_DIR, kinds[i], SDL_GLOB_CASEINSENSITIVE, &n);
        if (names && n > 0)
            SDL_asprintf(&found, VITA_DIR "%s", names[0]);
        SDL_free(names);
    }
    return found;
}
#endif
