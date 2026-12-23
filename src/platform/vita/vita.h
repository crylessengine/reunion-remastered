// What only the PS Vita has (vita.c).
#pragma once

// The player's folder: the game's data, the saves, reunion.ini and log.txt.
#define VITA_DIR "ux0:data/reunion/"

// Full clocks, and the log also goes to log.txt.
void vita_init(void);
// A ZIP or ISO the player copied into VITA_DIR, or nullptr. SDL_free it.
char *vita_find_archive(void);
