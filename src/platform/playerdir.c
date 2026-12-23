#include "platform/playerdir.h"

#include <SDL3/SDL.h>

#include "platform/vita/vita.h"

const char *playerdir(void)
{
    static char *dir;
    static bool asked;
    if (!asked) {
        asked = true;
#ifdef SDL_PLATFORM_VITA
        dir = SDL_strdup(VITA_DIR);
#else
        dir = SDL_GetPrefPath("Reunion", "Reunion");
#endif
    }
    return dir;
}

char *playerdir_path(const char *name)
{
    const char *d = playerdir();
    char *out = nullptr;
    if (d)
        SDL_asprintf(&out, "%s%s", d, name);
    return out;
}
